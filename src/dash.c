/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

DASH.C: Proteus Pharos on the Xbox (nxdk): shows everything on the drives and
starts it. pharos.c has what it looks like, library.c what there is.

Three threads: this one takes the buttons and paints, one goes over the drives,
and one gets the picture of the picked game, so neither ever holds up the list. */

#include "address.h"
#include "artist.h"
#include "draw.h"
#include "emulator.h"
#include "pharos.h"
#include "proteus.h"
#include "card.h"
#include "console.h"
#include "files.h"
#include "films.h"
#include "ftp.h"
#include "harbor.h"
#include "manager.h"
#include "mods.h"
#include "movie.h"
#include "pads.h"
#include "remote.h"
#include "renewal.h"
#include "settings.h"
#include "shopping.h"
#include "skin.h"
#include "update.h"

#include <SDL.h>
#include <SDL_image.h>
#include <hal/video.h>
#include <hal/xbox.h>
#include <lwip/netif.h>
#include <nvnetdrv.h>
#include <nxdk/mount.h>
#include <nxdk/net.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>

#define VERSION "0.4.1"
#define LIST_FILE "D:\\library.txt"
#define MARKS_FILE "D:\\marks.txt"
/* which game of which emulator was started, to be there again after it */
#define PLACE_FILE "D:\\place.txt"
/* which game has which video */
#define FILMS_FILE "D:\\films.txt"
#define LOG_FILE "D:\\pharos.log"
#define SETTINGS_FILE "D:\\settings.txt"
#define SKINS_FOLDER "D:\\skins"
#define EEPROM_FILE "D:\\eeprom.bin"
enum { TRIGGER = 12000, SETTLE = 90, FILM_AFTER = 1200, NOTICE_TIME = 3000, REPEAT_AFTER = 350, REPEAT_EVERY = 70 };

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
static settings set;
static manager filing;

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

#ifdef DEV
/* how far it got, on the drive after every step: when the console does not come back this is what is left */
static void trail(const char *where, const char *words)
{
	static char text[1200];
	static int length;
	file out = file_create(where);

	length += snprintf(text + length, sizeof(text) - length, "%u %s\r\n", (unsigned)GetTickCount(), words);
	if (length > (int)sizeof(text) - 200)
		length = 0;
	if (out)
	{
		file_write(out, text, strlen(text));
		file_flush(out);
		file_close(out);
	}
}
#else
#define trail(where, words)
#endif
#define LEAVE_FILE "D:\\leave.txt"
#define START_FILE "D:\\start.txt"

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
	trail(START_FILE, "drives r there");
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
enum { CABLE = 1, TOO_HOT = 75 };
static char ftp_drives[DRIVES + 2];
static volatile int net_there, net_started;
static volatile long going;	/* quiet() */
static volatile int watcher_out, card_busy;
static int files_came;
static volatile int skin_changed, got_hot;
static uint32_t skin_stamp;
static char skin_folder[PATH_SIZE];	/* "" for the clay one */

/* another number when a file in there is another one */
static uint32_t stamp_of(const char *folder)
{
	char name[60], path[PATH_SIZE + 60];
	void *state = 0;
	uint32_t sum = 0;
	int i;

	for (i = 0; folder[0] && i < 40 && folder_next(&state, folder, 1, name, sizeof(name)); i++)
	{
		snprintf(path, sizeof(path), "%s\\%s", folder, name);
		sum = sum * 31 + file_stamp(path);
	}
	folder_stop(&state);
	return sum;
}

/* the drives come first: both at once would only make both slow */
static int watcher(void *unused)
{
	ftp_settings serve = { .port = 21, .user = "xbox", .drives = ftp_drives };
	uint64_t all, left;
	MM_STATISTICS memory;
	ftp_state people;
	int i, count, cpu, board, turn = 0, asked = 0, checked = 0, serving = 0, timed = 0, lost = 0;

	(void)unused;
	wait_for_drives();
	for (i = -1, count = 0; i < DRIVES; i++)
		if (drive_size(i < 0 ? 'C' : drives[i].letter, &left))
			ftp_drives[count++] = i < 0 ? 'C' : drives[i].letter;
	if (monitor_there())
		now.trouble = "debug mode has it";
	for (;; Sleep(500), turn++)
	{
		while (going)
		{
			watcher_out = 1;
			Sleep(100);
		}
		if (!monitor_there())
		{
			if (!(PhyGetLinkState(TRUE) & CABLE))
			{
				net_there = checked = 0;
				now.trouble = "the cable is not in";
			}
			else if (!asked)
			{
				now.trouble = "asking the router";
				/* (when that does not answer it goes on asking by itself) */
				net_started = address_start();
				asked = 1;
				trail(START_FILE, net_started ? "the network card runs" : "the network card did not start");
			}
			else if (!net_started)
			{
				/* (every 6 seconds. Without this it stayed off until the xbox was turned off) */
				now.trouble = "the network card does not start";
				if (++lost % 12 == 0 && !going)
				{
					net_started = address_start();
					trail(START_FILE, net_started ? "the network card runs now" : "the network card did not start again");
				}
			}
			else if (!checked && address_there())
			{
				/* (an address by hand that is for another network) */
				address_check(&going);
				checked = 1;
			}
			else if (!(net_there = address_there()))
			{
				/* (every 6 seconds, n every third time the cable gets a new start) */
				now.trouble = "the router does not answer";
				if (++lost % 12 == 0)
				{
					char words[240];

					card_words(words, sizeof(words));
					trail(START_FILE, words);
					card_again(lost % 36 == 0);
					if (lost % 24 == 0)
						address_ask();
				}
			}
			else
				lost = 0;
			if (net_there && !serving)
			{
				serve.locked = set.open_c ? "" : "C";
				strcpy(serve.password, set.password);
				serving = ftp_start(&serve);
				if (serving && !set.ftp)
					ftp_open(0);
				remote_start(0);
			}
		}
		/* (3 tries, a minute between them) */
		if (net_there && set.net_clock && timed < 3 && turn % 120 == 20)
			timed = console_ask_time() ? 3 : timed + 1;
		/* somebody makes a skin over there: show it when it is saved */
		ftp_get(&people);
		if (people.people && !people.getting && !skin_changed && turn % 2 && skin_folder[0] && stamp_of(skin_folder) != skin_stamp)
			skin_changed = 1;
		if (turn % 4 || !(now.menu || now.files || set.fan))
			continue;
		console_heat(&cpu, &board);
		now.cpu = cpu, now.board = board;
		if (set.fan && cpu >= TOO_HOT && !got_hot)
		{
			console_fan(0);
			got_hot = 1;
		}
		if (!now.menu && !now.files)
			continue;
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
			files_came = 0, now.files ? (void)0 : notice("files came in. START n look for new things");
	}
}

/* 1 when nothing comes in, or when they press it once more anyway */
static int may_leave(void)
{
	static DWORD asked;
	ftp_state state;

	ftp_get(&state);
	if (!(state.getting || working.running) || (asked && GetTickCount() - asked < 5000))
		return 1;
	asked = GetTickCount();
	notice(working.running ? "its still busy w ur files. again to do it anyway" : "a pc is still sending files. again to do it anyway");
	return 0;
}

/* ---------- the picture and the words of the picked one */

typedef struct { char folder[PATH_SIZE], film[PATH_SIZE]; int wide, high, in_emulator, kind, has_back; about it; uint32_t art[ART_WIDE * ART_HIGH], back[BACK_WIDE * BACK_HIGH]; } details;

static details shelf_card[2];		/* one is shown, the other one is filled */
static int shown_card;
static SDL_mutex *lock;
static SDL_sem *wanted_now;
static char wanted[PATH_SIZE];
static int wanted_in_emulator, wanted_kind;
static volatile int card_ready;		/* the other one is what was wanted */

/* as big as it fits, every point the middle of what it covers. What can be seen
through (cases, discs) gets the color of the panel behind it */
static void shrink(const SDL_Surface *from, int most_wide, int most_high, uint32_t *out, int *out_wide, int *out_high)
{
	const uint32_t BEHIND_R = INSET >> 16, BEHIND_G = INSET >> 8 & 255, BEHIND_B = INSET & 255;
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

/* a picture that fills the whole screen, only as big as a thing that is out of focus has to be */
static int load_back(const char *path, uint32_t *out)
{
	SDL_Surface *raw, *flat;
	int x, y, i, j, good = 0;

	if (!file_exists(path) || !(raw = IMG_Load(path)))
		return 0;
	if (raw->w >= 16 && raw->h >= 16 && raw->w <= 2048 && raw->h <= 2048 && (flat = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ARGB8888, 0)))
	{
		/* (the middle of it, in the shape of the screen) */
		int high = flat->w * BACK_HIGH > flat->h * BACK_WIDE ? flat->h : flat->w * BACK_HIGH / BACK_WIDE;
		int wide = high * BACK_WIDE / BACK_HIGH, left = (flat->w - wide) / 2, top = (flat->h - high) / 2;

		for (y = 0; y < BACK_HIGH; y++)
			for (x = 0; x < BACK_WIDE; x++)
			{
				int x0 = left + x * wide / BACK_WIDE, x1 = left + (x + 1) * wide / BACK_WIDE, y0 = top + y * high / BACK_HIGH, y1 = top + (y + 1) * high / BACK_HIGH;
				uint32_t r = 0, g = 0, b = 0, count;

				x1 = x1 > x0 ? x1 : x0 + 1, y1 = y1 > y0 ? y1 : y0 + 1;
				for (j = y0; j < y1; j++)
					for (i = x0; i < x1; i++)
					{
						uint32_t dot = ((const uint32_t *)((const uint8_t *)flat->pixels + j * flat->pitch))[i];

						r += dot >> 16 & 255, g += dot >> 8 & 255, b += dot & 255;
					}
				count = (x1 - x0) * (y1 - y0);
				out[y * BACK_WIDE + x] = r / count << 16 | g / count << 8 | b / count;
			}
		SDL_FreeSurface(flat);
		good = 1;
	}
	SDL_FreeSurface(raw);
	return good;
}

static films *film_list;		/* 0: not there yet */
static SDL_mutex *film_lock;
static volatile int film_busy, film_asked, film_new;

static int film_progress(int percent, const char *what) { (void)percent, (void)what; return going; }

static void load_card(details *card)
{
	/* (Boxfront.png: the ReduX emulators have those) */
	static const char *const names[] = { "_resources\\artwork\\poster.jpg", "default.tbn", "Boxfront.png", "icon.png", "default.jpg", "folder.jpg" };
	static const char *const backs[] = { "_resources\\artwork\\fanart-blur.jpg", "_resources\\artwork\\fanart.jpg", "fanart.jpg" };
	char path[PATH_SIZE + 50];
	unsigned i;

	card->wide = card->high = card->has_back = 0;
	card->film[0] = 0;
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
	for (i = 0; i < sizeof(backs) / sizeof(backs[0]) && !card->has_back && set.art; i++)
	{
		snprintf(path, sizeof(path), "%s\\%s", card->folder, backs[i]);
		card->has_back = load_back(path, card->back);
	}
	if (set.film)
	{
		SDL_LockMutex(film_lock);
		films_find(film_list, card->folder, card->kind, card->film, sizeof(card->film));
		SDL_UnlockMutex(film_lock);
	}
}

/* goes over the folder of the dragon dashboard, if it is on here. The list of it is next to
pharos after that, n only looking for new things makes it again */
static void find_films(int again)
{
	static const char *const places[] = { "Apps", "Dashboards", "Dashboard" };
	films *all = malloc(sizeof(*all));
	char root[60];
	int i, k, stopped = 0;

	if (!all)
		return;
	if (again || !films_load(all, FILMS_FILE))
	{
		films_begin(all);
		for (i = 0; i < DRIVES; i++)
			for (k = 0; k < (int)(sizeof(places) / sizeof(places[0])); k++)
			{
				snprintf(root, sizeof(root), "%c:\\%s\\Dragon\\- Dragon Media", drives[i].letter, places[k]);
				if (!stopped && what_is(root) == 2)
					films_look(all, root, film_progress, &stopped);
			}
		if (!stopped)
			films_save(all, FILMS_FILE);
	}
	SDL_LockMutex(film_lock);
	free(film_list);
	film_list = all;
	SDL_UnlockMutex(film_lock);
	film_new = 1;
}

static int filmer(void *unused)
{
	(void)unused;
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	wait_for_drives();
	while (film_asked && !going)
	{
		int again = film_asked > 1;

		film_asked = 0;
		find_films(again);
	}
	film_busy = 0;
	return 0;
}

/* again: not the list of the last time */
static void films_now(int again)
{
	if (!set.film)
		return;
	film_asked = again + 1;
	if (film_busy)
		return;
	film_busy = 1;
	if (!SDL_CreateThread(filmer, "filmer", NULL))
		film_busy = 0;
}

/* ---------- the years n ratings in the list: each one is in a file of its own, so they come one by one when
nothing else is going on. Kept by a number made of the folder's name */

enum { FACTS = 8192, FACT_NONE, FACT_ASKED, FACT_THERE };
typedef struct { uint32_t number; uint16_t year; uint8_t rating, state; } fact;
static fact facts[FACTS];
static char fact_folder[PATH_SIZE];
static volatile int fact_state = FACT_NONE;
static int fact_year, fact_rating;

static fact *fact_of(const char *folder)
{
	uint32_t number = 2166136261u;
	int i, tries;

	for (; *folder; folder++)
		number = (number ^ (uint8_t)*folder) * 16777619u;
	for (i = number % FACTS, tries = 0; facts[i].state && facts[i].number != number && tries < 64; tries++)
		i = (i + 1) % FACTS;
	/* (all of that is taken: the one here makes room) */
	if (facts[i].number != number)
		memset(&facts[i], 0, sizeof(facts[i]));
	facts[i].number = number;
	return &facts[i];
}

static void fact_for(const program *one, int *year, int *rating)
{
	const fact *it = fact_of(one->folder);

	*year = it->year, *rating = it->rating;
}

/* on the librarian's thread */
static void load_fact(void)
{
	static about it;

	about_load(&it, fact_folder);
	fact_year = atoi(it.year);
	fact_rating = it.rating;
	fact_state = FACT_THERE;
}

/* the next one that can be seen n is not known yet */
static void facts_now(void)
{
	int i;

	now.fact = set.art && here == &drives_have ? fact_for : 0;
	if (fact_state == FACT_THERE)
	{
		fact *it = fact_of(fact_folder);

		it->year = (uint16_t)fact_year, it->rating = (uint8_t)fact_rating, it->state = 1;
		fact_state = FACT_NONE;
	}
	if (fact_state != FACT_NONE || !now.fact || !now.ready || now.looking || now.menu || now.files || now.store || now.gallery)
		return;
	for (i = now.row - PHAROS_ROWS; i < now.row + PHAROS_ROWS; i++)
		if (i >= 0 && i < here->shown_count && !fact_of(here->list[here->shown[i]].folder)->state)
		{
			snprintf(fact_folder, sizeof(fact_folder), "%s", here->list[here->shown[i]].folder);
			fact_state = FACT_ASKED;
			SDL_SemPost(wanted_now);
			return;
		}
}

/* ---------- the gallery: every kind of picture there is of it */

static const struct { const char *file, *caption; } kinds[] =
{
	{ "_resources\\artwork\\poster.jpg", "box" }, { "Boxfront.png", "box" }, { "default.tbn", "box" },
	{ "_resources\\artwork\\dual3d.png", "box n disc" }, { "_resources\\artwork\\opencase.png", "open case" },
	{ "_resources\\artwork\\cd.png", "disc" }, { "_resources\\artwork\\banner.png", "banner" },
	{ "_resources\\artwork\\fanart.jpg", "fan art" }, { "fanart.jpg", "fan art" },
	{ "_resources\\artwork\\synopsis.jpg", "back" }, { "_resources\\artwork\\synopsis.png", "back" },
	{ "_resources\\artwork\\alt_synopsis.jpg", "the other back" }, { "_resources\\artwork\\cdposter.png", "disc n poster" }
};
enum { SHOTS = 16, PAGES = (ART_KINDS > 16 ? ART_KINDS : 16) + SHOTS + 3 };
_Static_assert(sizeof(kinds) / sizeof(kinds[0]) <= 16, "PAGES");

static struct { char file[PATH_SIZE + 90]; const char *caption; int reading; } pages[PAGES];	/* no file: its words */
static uint32_t big[BIG_WIDE * BIG_HIGH];
static char big_path[PATH_SIZE + 90];
static volatile int big_wanted, big_done;
static int big_wide, big_high, big_most_wide = BIG_WIDE, big_most_high = BIG_HIGH;

static void add_page(const char *path, const char *caption)
{
	snprintf(pages[now.pages].file, sizeof(pages[0].file), "%s", path);
	pages[now.pages].reading = READ_NOTHING;
	pages[now.pages++].caption = caption;
}

static void find_pages(const char *folder)
{
	char path[PATH_SIZE + 90], name[60];
	void *state = 0;
	int i;

	now.pages = now.page = now.skip = 0;
	/* (what it is comes first, like on the other dashboards) */
	if (about_any(&now.it))
	{
		add_page("", "about");
		pages[0].reading = READ_STORY;
		if (here == &drives_have)
		{
			add_page("", "all about it");
			pages[1].reading = READ_FACTS;
		}
	}
	if (set.film && now.ready && shelf_card[shown_card].film[0])
	{
		add_page("", "video");
		pages[now.pages - 1].reading = READ_FILM;
	}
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
}

static void turn_page(int to)
{
	now.big_wide = now.reading = now.skip = 0;
	if (!now.pages)
		return;
	now.page = (to + now.pages) % now.pages;
	now.caption = pages[now.page].caption;
	if (!pages[now.page].file[0])
	{
		now.reading = pages[now.page].reading;
		return;
	}
	SDL_LockMutex(lock);
	snprintf(big_path, sizeof(big_path), "%s", pages[now.page].file);
	big_most_wide = BIG_WIDE, big_most_high = BIG_HIGH;
	big_wanted++;
	SDL_UnlockMutex(lock);
	SDL_SemPost(wanted_now);
}

static void load_big(void)
{
	static uint32_t work[BIG_WIDE * BIG_HIGH];
	char path[sizeof(big_path)];
	int number, wide, high, most_wide, most_high;

	SDL_LockMutex(lock);
	number = big_wanted;
	most_wide = big_most_wide, most_high = big_most_high;
	snprintf(path, sizeof(path), "%s", big_path);
	SDL_UnlockMutex(lock);
	load_picture(path, most_wide, most_high, work, &wide, &high);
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

		card_busy = 0;
		SDL_SemWait(wanted_now);
		card_busy = 1;
		if (going)
			continue;
		if (big_done != big_wanted)
		{
			load_big();
			continue;
		}
		if (fact_state == FACT_ASKED)
		{
			load_fact();
			continue;
		}
		/* (the main thread does not turn them round while card_ready is 0) */
		while (card_ready && !going)
			Sleep(5);
		if (going)
			continue;
		SDL_LockMutex(lock);
		card = &shelf_card[!shown_card];
		snprintf(card->folder, sizeof(card->folder), "%s", wanted);
		card->in_emulator = wanted_in_emulator;
		card->kind = wanted_kind;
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
	static uint32_t wall[HEIGHT * WIDTH];
	static const details *wall_of;
	const program *one = picked();
	const details *card;

	if (card_ready)
	{
		shown_card ^= 1;
		card_ready = 0;
		wall_of = 0;
	}
	card = &shelf_card[shown_card];
	if (!one || now.looking || !set.art)
		now.wall = 0;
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
	/* (while the list moves it stays the one that it was) */
	if (now.ready && set.art && wall_of != card)
	{
		wall_of = card;
		now.wall = card->has_back ? wall : 0;
		if (card->has_back)
			pharos_wall(card->back, wall);
	}
	if (now.ready)
		now.it = card->it;
	else
		memset(&now.it, 0, sizeof(now.it));
	if (!now.ready && strcmp(asked, one->folder) && GetTickCount() - since >= SETTLE)
	{
		SDL_LockMutex(lock);
		snprintf(wanted, sizeof(wanted), "%s", one->folder);
		wanted_in_emulator = here == &emulator_has;
		wanted_kind = one->kind;
		SDL_UnlockMutex(lock);
		snprintf(asked, sizeof(asked), "%s", one->folder);
		SDL_SemPost(wanted_now);
	}
	else if (now.ready)
		asked[0] = 0;
}

/* the video of the picked one begins when people stay on it. Whatever else the drive has to do comes first */
static void film_now(void)
{
	static char last[PATH_SIZE];
	static DWORD since;
	const details *card = &shelf_card[shown_card];
	const program *one = picked();
	int big_one = now.gallery && now.reading == READ_FILM;
	int may = one && now.ready && set.film && card->film[0] && !now.looking && !now.menu && !now.files && !now.store && !now.typing && !now.ask && !now.code
		&& !now.saver && !now.ftp_busy && !working.running && !mods.busy && !shopping.busy && (!now.gallery || big_one);

	if (film_new)
	{
		film_new = 0;
		/* (there is one for it now, maybe) */
		if (one && now.ready && !card->film[0])
			shelf_card[shown_card].folder[0] = 0;
	}
	if (!may || strcmp(last, card->folder))
	{
		snprintf(last, sizeof(last), "%s", may ? card->folder : "");
		since = GetTickCount();
	}
	if (may && !big_one && GetTickCount() - since < FILM_AFTER)
		may = 0;
	movie_want(may ? card->film : "", big_one ? BIG_WIDE : ART_WIDE, big_one ? BIG_HIGH : ART_HIGH, set.film == FILM_LOUD);
	now.film = may ? movie_picture(&now.film_wide, &now.film_high) : 0;
}

/* ---------- going over the drives */

static volatile int stop_looking, look_done, open_done;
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
	if (fact_state == FACT_NONE)
		memset(facts, 0, sizeof(facts));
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

/* ---------- pictures for the ones that have none, from the net */

static int art_asked;			/* go over all of them */
static uint32_t art_tried[256];		/* those that people stood on */

static uint32_t number_of(const char *folder)
{
	uint32_t number = 2166136261u;

	for (; *folder; folder++)
		number = (number ^ (uint8_t)*folder) * 16777619u;
	return number | 1;
}

/* every folder that there can be something for, like artist_go wants them */
static char *art_folders(void)
{
	uint32_t size = 1, at = 0;
	char *all;
	int i;

	for (i = 0; i < drives_have.count; i++)
		size += strlen(drives_have.list[i].folder) + 1;
	if (!(all = malloc(size)))
		return 0;
	for (i = 0; i < drives_have.count; i++)
		if (drives_have.list[i].kind != KIND_OPENBOR)
		{
			strcpy(all + at, drives_have.list[i].folder);
			at += strlen(all + at) + 1;
		}
	all[at] = 0;
	return all;
}

static void art_now(void)
{
	static int news, was;
	const program *one = picked();
	char words[80], *folders;
	uint32_t number;

	artist.pause = now.looking || checking || now.ftp_busy || working.running || mods.busy || shopping.busy;
	if (news != artist.news)
	{
		news = artist.news;
		/* (what is known of it was from before) */
		fact_of(artist.folder)->state = 0;
		if (!strcmp(shelf_card[shown_card].folder, artist.folder) && !now.gallery)
			shelf_card[shown_card].folder[0] = 0;
	}
	if (was && !artist.busy)
	{
		if (artist.trouble)
			notice(artist.trouble);
		else if (artist.got)
		{
			snprintf(words, sizeof(words), "%d game%s got pictures", artist.got, artist.got == 1 ? "" : "s");
			notice(words);
		}
	}
	was = artist.busy;
	if (!set.get_art || !net_there || !drives_ready || now.looking || checking || going || card_ready)
		return;
	if (art_asked && !artist.busy)
	{
		if ((folders = art_folders()) && !artist_go(folders))
			free(folders);
		art_asked = 0;
		return;
	}
	/* the one that they look at comes first */
	if (!one || here != &drives_have || !now.ready || now.art_wide || one->kind == KIND_OPENBOR)
		return;
	number = number_of(one->folder);
	if (art_tried[number % 256] == number)
		return;
	art_tried[number % 256] = number;
	if (artist.busy)
		artist_first(one->folder);
	else if ((folders = calloc(1, strlen(one->folder) + 2)))
	{
		strcpy(folders, one->folder);
		if (!artist_go(folders))
			free(folders);
	}
}

/* ---------- starting one */

/* Before anything else starts: nobody uses the drives any more, n the network card is off. A restart
while a drive is still reading leaves it hanging for whoever comes next (error 21 on a real one), n the
card would go on writing in memory that is somebody else's by then */
static void quiet(void)
{
	char words[120];
	int i;

	snprintf(words, sizeof(words), "leaving. checking %d card %d work %d mods %d ftp %d looking %d", checking, card_busy, working.running, mods.busy, ftp_still_in(), now.looking);
	trail(LEAVE_FILE, words);
	going = 1;
	stop_checking = stop_looking = 1;
	working.stop = 1;
	movie_end();
	artist_stop(1);
	renewal_stop();
	mods.stop = shopping.stop = 1;
	ftp_open(0);
	for (i = 0; i < 800 && (checking || card_busy || working.running || mods.busy || shopping.busy || film_busy || artist.busy || renewal.busy || ftp_still_in() || !drives_ready
		|| (now.looking && !look_done && !open_done) || (!watcher_out && i < 300)); i++)
		Sleep(10);
	snprintf(words, sizeof(words), "waited %d. checking %d card %d work %d mods %d ftp %d watcher out %d", i, checking, card_busy, working.running, mods.busy, ftp_still_in(), watcher_out);
	trail(LEAVE_FILE, words);
	harbor_stop();
	if (net_started)
		nvnetdrv_stop();
	net_started = net_there = 0;
	/* (halo did not see the controller on a real one) */
	pads_stop();
	trail(LEAVE_FILE, "the network n the pads r off, now it goes");
	/* (what a drive still has to write) */
	Sleep(200);
}

static void black(void)
{
	memset(canvas, 0, sizeof(canvas));
	show();
	show();
	quiet();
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
	films_now(1);
	art_asked = 1;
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

static char input[INPUT_SIZE];		/* what is typed when it is not the search */

static void type(int key)
{
	char *to = now.input ? input : now.search;
	int length = strlen(to);

	if (pharos_key(now.keys, key) == '\b')
	{
		if (length)
			to[length - 1] = 0;
	}
	else if (length < (now.input ? INPUT_SIZE : SEARCH_SIZE) - 1)
	{
		to[length] = pharos_key(now.keys, key);
		to[length + 1] = 0;
	}
	if (now.input)
		return;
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
	case SDL_CONTROLLER_BUTTON_DPAD_DOWN: now.skip += pharos_more ? 3 : 0; break;
	case SDL_CONTROLLER_BUTTON_DPAD_UP: now.skip = now.skip > 3 ? now.skip - 3 : 0; break;
	case SDL_CONTROLLER_BUTTON_A: now.gallery = 0; start(); break;
	case SDL_CONTROLLER_BUTTON_X:
		one->favourite ^= 1;
		library_save_marks(here, marks_file);
		break;
	case SDL_CONTROLLER_BUTTON_Y:
	case SDL_CONTROLLER_BUTTON_B: now.gallery = 0; break;
	}
}

/* ---------- the skin, the settings */

static void save_settings(void)
{
	char text[600];
	int length = settings_write(&set, text, sizeof(text));
	file out = file_create(SETTINGS_FILE);
	int good = out && file_write(out, text, length);

	if (out)
		good &= file_close(out);
	if (!good)
		notice("could not write that down, is this a disc?");
}

/* a picture of a skin, with its holes */
static int load_sprite(const char *path, sprite *out, char *why, int size)
{
	SDL_Surface *raw = IMG_Load(path), *flat = 0;
	int y;

	out->pixels = 0;
	if (raw && raw->w <= WIDTH && raw->h <= HEIGHT)
		flat = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ARGB8888, 0);
	if (!raw)
		snprintf(why, size, "not a png that works");
	else if (!flat)
		snprintf(why, size, "its %dx%d, too big", raw->w, raw->h);
	if (flat && (out->pixels = malloc(flat->w * flat->h * 4)))
	{
		out->wide = flat->w, out->high = flat->h;
		for (y = 0; y < flat->h; y++)
			memcpy(out->pixels + y * flat->w, (uint8_t *)flat->pixels + y * flat->pitch, flat->w * 4);
	}
	else if (flat)
		snprintf(why, size, "no memory left for it");
	SDL_FreeSurface(flat);
	SDL_FreeSurface(raw);
	return !!out->pixels;
}

/* puts set.skin on. The clay one when it is gone */
static void wear(void)
{
	char wrong[80] = "", folder[PATH_SIZE];

	snprintf(folder, sizeof(folder), SKINS_FOLDER "\\%s", set.skin);
	/* (the watcher does not look while this is empty) */
	skin_folder[0] = 0;
	if (set.skin[0])
		skin_stamp = stamp_of(folder);
	if (!set.skin[0] || !skin_load(folder, load_sprite, wrong, sizeof(wrong)))
	{
		if (set.skin[0])
			notice("that skin has no skin.txt");
		skin_load(0, 0, wrong, sizeof(wrong));
	}
	pharos_dress();
	if (set.skin[0])
		strcpy(skin_folder, folder);
	skin_changed = 0;
	if (wrong[0])
		notice(wrong);
}

static void load_settings(void)
{
	static char text[2048];
	file in = file_open(SETTINGS_FILE);
	uint32_t length;

	settings_plain(&set);
	if (in)
	{
		length = file_size(in);
		length = length < sizeof(text) ? length : sizeof(text) - 1;
		if (file_read(in, text, length))
		{
			text[length] = 0;
			settings_read(&set, text);
		}
		file_close(in);
	}
	wear();
	if (set.fan)
		console_fan(set.fan);
	if (set.light)
		console_light(set.light);
}

/* the folder that comes after (1) or before (-1) this one, "" is the clay one */
static void next_skin(int way)
{
	static char names[SKINS][43];
	char path[PATH_SIZE];
	void *state = 0;
	int count = 1, at = 0, i;

	names[0][0] = 0;
	while (count < SKINS && folder_next(&state, SKINS_FOLDER, 0, names[count], sizeof(names[0])))
	{
		snprintf(path, sizeof(path), SKINS_FOLDER "\\%s\\skin.txt", names[count]);
		if (file_exists(path))
			count++;
	}
	folder_stop(&state);
	for (i = 0; i < count; i++)
		if (!strcmp(names[i], set.skin))
			at = i;
	if (count == 1)
		notice("there r no others. they go in the skins folder");
	strcpy(set.skin, names[(at + way + count) % count]);
	wear();
}

/* ---------- the menus. What each line says is made again after every button */

enum { MENU_MAIN, MENU_SETTINGS, MENU_FILES, MENU_GAME, MENU_MODS, MENU_HARBOR };
enum { MAIN_LOOK, MAIN_FILES, MAIN_STORE, MAIN_SETTINGS, MAIN_HARBOR, MAIN_RANDOM, MAIN_DISC, MAIN_RESTART, MAIN_OFF, MAIN_ROWS };
enum { SET_SKIN, SET_ART, SET_GET, SET_FILM, SET_SAVER, SET_FTP, SET_PASSWORD, SET_LOCK, SET_UPDATE, SET_CLOCK, SET_ZONE, SET_FAN, SET_LIGHT, SET_EEPROM, SET_CACHES, SET_ROWS };
enum { FILE_PUT, FILE_COPY, FILE_MOVE, FILE_RENAME, FILE_FOLDER, FILE_DELETE, FILE_ALL, FILE_START, FILE_STOP, FILE_LEAVE, FILE_ROWS };
enum { GAME_START, GAME_MODS, GAME_FAVOURITE, GAME_ART, GAME_FILES, GAME_SAVES, GAME_ROWS };
enum { MODS_PUT = PATCH_ROWS, MODS_GET, MODS_LOOK, MODS_OTHER, MODS_LINES = PATCH_ROWS + 6 };
static int menu_which;
static pharos_row rows[MODS_LINES];
static int mods_line[MODS_LINES];	/* what the lines of the mods menu are: a row of the sheet or a MODS_ one */
static int mods_update, mods_sure;	/* it is the title update of the game. sure: B was pressed w changes */

/* what fits comes first, then what can be done, n at the end what is for another version of the game */
static void fill_mods(void)
{
	static char names[PATCH_ROWS][PATCH_NAME + 4], why[PATCH_ROWS][PATCH_ABOUT + 60], title[80], count[24];
	const patch_sheet *all = &mods_sheet;
	int i, k = 0, pass, tools = 0, any = 0;

	snprintf(title, sizeof(title), mods_update ? "mods: update of %s" : "mods: %s", picked() ? picked()->name : "");
	now.menu_title = title;
	if (mods.busy && mods.what != MODS_APPLY)
	{
		rows[0] = (pharos_row){ "", 0, 0 };
		now.menu_rows = 1, now.menu_row = 0;
		return;
	}
	for (i = 0; i < all->rows; i++)
		any |= all->row[i].on;
	if (all->fit)
	{
		mods_line[k] = MODS_PUT;
		rows[k++] = (pharos_row){ "put it in", mods_changed() ? "not yet" : any ? "its in" : "nothing is in", any ? "turn all of it off n put that in, n its ur own game again" : "turn on what u want, then come back to this one" };
	}
	for (pass = 0; pass < 2; pass++)
	{
		for (i = pass ? all->fit : 0; i < (pass ? all->rows : all->fit); i++)
		{
			const patch_row *one = &all->row[i];

			snprintf(names[i], sizeof(names[i]), "%s%s", one->parent >= 0 ? "   " : "", one->label);
			snprintf(why[i], sizeof(why[i]), "%s%s%s%s", one->heavy ? "might want 128 MB. " : "", one->more ? "needs other files too. " : "", one->about[0] ? one->about : one->author[0] ? "by " : "",
				one->about[0] ? "" : one->author);
			mods_line[k] = i;
			rows[k++] = (pharos_row){ names[i], one->out ? "no" : one->on ? one->partly ? "partly" : "on" : "off", why[i] };
		}
		if (tools++)
			break;
		if (mods.update || mods_update)
		{
			mods_line[k] = MODS_OTHER;
			rows[k++] = (pharos_row){ mods_update ? "the game itself" : "its title update", 0, "an update has its own xbe, so its own patches" };
		}
		snprintf(count, sizeof(count), "%d here", mods.count);
		mods_line[k] = MODS_GET;
		rows[k++] = (pharos_row){ "get jays patches", count, "720p, widescreen n more, by jay n friends, from github" };
		mods_line[k] = MODS_LOOK;
		rows[k++] = (pharos_row){ "look for newer dx", 0, "asks the makers of whats in the recomps folder" };
	}
	now.menu_rows = k;
}

/* ---------- harbor: whose Xbox it is, their friends n their discord. harbor.c does the work */

enum { HARBOR_XBOX, HARBOR_DISCORD, HARBOR_SHOW, HARBOR_FRIEND, HARBOR_NIGHT, HARBOR_NOTE };
static harbor_state harbor;
static int harbor_line[HERE_FRIENDS + 6];

static const char *harbor_network(int wanted)
{
	(void)wanted;		/* (the watcher is at it all the time) */
	if (net_there)
		return 0;
	return !now.trouble || !strcmp(now.trouble, "asking the router") ? "" : now.trouble;
}

static void fill_harbor(void)
{
	static char called[60], friends[HERE_FRIENDS][120], night[90], mail[60];
	const here_seen *seen = &harbor.seen;
	int k = 0, i, busy = harbor.step == HARBOR_BUSY;

	now.menu_title = "harbor";
	snprintf(called, sizeof(called), "%s%s%s. A links it again", harbor.key, harbor.name[0] ? ", " : "", harbor.name);
	harbor_line[k] = HARBOR_XBOX;
	rows[k++] = (pharos_row){ "this xbox", busy ? "one sec" : harbor.gone ? "not linked any more" : harbor.user[0] ? harbor.user : "not linked",
		busy ? harbor.words : harbor.user[0] && !harbor.gone ? called : "A links it: friends, records n game nights, once for every game" };
	if (harbor.user[0] && !harbor.gone && seen->discord != DISCORD_UNKNOWN && seen->discord != DISCORD_OFF)
	{
		harbor_line[k] = HARBOR_DISCORD;
		rows[k++] = (pharos_row){ "discord", seen->discord == DISCORD_LINKED ? seen->discord_name : seen->discord == DISCORD_BUSY ? "one sec" : "not linked",
			seen->discord == DISCORD_LINKED ? "unlink it on xboxhomebrew.store/account" : seen->discord == DISCORD_WRONG ? seen->words : "A links it" };
		if (seen->discord == DISCORD_LINKED && seen->shown != SHOWN_CANNOT)
		{
			harbor_line[k] = HARBOR_SHOW;
			rows[k++] = (pharos_row){ "show it on discord", seen->shown == SHOWN_YES ? "on" : "off",
				seen->shown == SHOWN_ASK ? "discord asks u once if thats ok" : "what ur playin, for who sees ur profile" };
		}
	}
	for (i = 0; i < HERE_FRIENDS && i < seen->on; i++)
	{
		const here_friend *one = &seen->friends[i];

		snprintf(friends[i], sizeof(friends[i]), "%s%s%s", one->open ? "has a room open, u can join" : "is on right now", one->text[0] ? ". " : "", one->text);
		harbor_line[k] = HARBOR_FRIEND;
		rows[k++] = (pharos_row){ one->name, one->game, friends[i] };
	}
	if (seen->event[0])
	{
		snprintf(night, sizeof(night), "%s, %s", seen->event, seen->event_game);
		harbor_line[k] = HARBOR_NIGHT;
		rows[k++] = (pharos_row){ "game night", seen->event_minutes ? "soon" : "on now", night };
	}
	if (seen->unread)
	{
		snprintf(mail, sizeof(mail), "%d", seen->unread);
		harbor_line[k] = HARBOR_NOTE;
		rows[k++] = (pharos_row){ "new messages", mail, "read em on harbor.xboxhomebrew.store" };
	}
	now.menu_rows = k;
	if (now.menu_row >= k)
		now.menu_row = k - 1;
}

static void do_harbor(void)
{
	const here_seen *seen = &harbor.seen;

	switch (harbor_line[now.menu_row])
	{
	case HARBOR_XBOX: harbor_link(); break;
	case HARBOR_DISCORD:
		if (seen->discord == DISCORD_NONE || seen->discord == DISCORD_WRONG)
			harbor_discord(HERE_START);
		break;
	case HARBOR_SHOW: harbor_discord(seen->shown == SHOWN_YES ? HERE_HIDE : seen->shown == SHOWN_NO ? HERE_SHOW : HERE_START); break;
	}
}

/* a code is up: B stops it */
static void stop_code(void)
{
	if (harbor.step == HARBOR_CODE)
		harbor_cancel();
	else
		harbor_discord(HERE_STOP);
	now.code = 0;
}

static void fill_menu(void)
{
	static char art_state[24], saver_words[12], fan_words[12], zone_words[12], put_words[60];
	int zone = set.zone == ZONE_OF_XBOX ? console_zone() : set.zone;
	const program *one = picked();

	memset(rows, 0, sizeof(rows));
	now.menu = rows;
	if (menu_which == MENU_MODS)
	{
		fill_mods();
		return;
	}
	if (menu_which == MENU_HARBOR)
	{
		fill_harbor();
		return;
	}
	if (menu_which == MENU_MAIN)
	{
		now.menu_title = "back room", now.menu_rows = MAIN_ROWS;
		rows[MAIN_LOOK] = (pharos_row){ "look for new things", 0, "goes over all the drives again" };
		rows[MAIN_FILES] = (pharos_row){ "files", 0, "copy, move, delete, rename" };
		rows[MAIN_STORE] = (pharos_row){ "store", 0, "homebrew from xboxhomebrew.store, right onto a drive" };
		rows[MAIN_SETTINGS] = (pharos_row){ "settings", 0, "skins, ftp, fan, light, clock" };
		rows[MAIN_HARBOR] = (pharos_row){ "harbor", harbor.user[0] && !harbor.gone ? harbor.user : "not linked", "friends, discord n game nights" };
		rows[MAIN_RANDOM] = (pharos_row){ "u pick one", 0, "goes to any game on this shelf" };
		rows[MAIN_DISC] = (pharos_row){ "start the disc", 0, 0 };
		rows[MAIN_RESTART] = (pharos_row){ "restart the xbox", 0, "back to the dash it starts with" };
		rows[MAIN_OFF] = (pharos_row){ "turn it off", 0, 0 };
	}
	else if (menu_which == MENU_SETTINGS)
	{
		now.menu_title = "settings", now.menu_rows = SET_ROWS;
		snprintf(saver_words, sizeof(saver_words), set.saver ? "%d min" : "never", set.saver);
		snprintf(fan_words, sizeof(fan_words), set.fan ? "%d%%" : "auto", set.fan);
		snprintf(zone_words, sizeof(zone_words), "%c%d:%02d", zone < 0 ? '-' : '+', abs(zone) / 60, abs(zone) % 60);
		rows[SET_SKIN] = (pharos_row){ "skin", dress.name, "left n right. ur own go in the skins folder" };
		rows[SET_ART] = (pharos_row){ "the games' own art", set.art ? "on" : "off", "their fan art behind it all, years n ratings in the list" };
		if (artist.busy)
			snprintf(art_state, sizeof(art_state), "%d so far", artist.got);
		rows[SET_GET] = (pharos_row){ "get missing art", !set.get_art ? "off" : artist.busy ? art_state : "on", "for games w no pictures. they come from rocky5's xbmc4gamers" };
		rows[SET_FILM] = (pharos_row){ "videos", film_words[set.film], "from ur dragon folder, or a FolderArt.xmv next to the game" };
		rows[SET_SAVER] = (pharos_row){ "screen saver", saver_words, 0 };
		rows[SET_FTP] = (pharos_row){ "ftp server", set.ftp ? "on" : "off", "so a pc can put things on here" };
		rows[SET_PASSWORD] = (pharos_row){ "ftp password", set.password, "the user is xbox" };
		rows[SET_LOCK] = (pharos_row){ "drive C", set.open_c ? "open" : "locked", "locked: nobody breaks the system by accident" };
		rows[SET_UPDATE] = (pharos_row){ "new versions", set.update ? "on" : "off", "looks for a newer pharos after a start. it asks before it puts it in" };
		rows[SET_CLOCK] = (pharos_row){ "clock from the net", set.net_clock ? "on" : "off", "asks pool.ntp.org after a start" };
		rows[SET_ZONE] = (pharos_row){ "time zone", zone_words, 0 };
		rows[SET_FAN] = (pharos_row){ "fan", fan_words, "at 75 degrees it goes back to auto by itself" };
		rows[SET_LIGHT] = (pharos_row){ "front light", light_words[set.light], 0 };
		rows[SET_EEPROM] = (pharos_row){ "back up the eeprom", 0, "eeprom.bin next to pharos. keep it on ur pc, n keep it private" };
		rows[SET_CACHES] = (pharos_row){ "clear the caches", 0, "X: Y: n Z:, games make them again" };
	}
	else if (menu_which == MENU_FILES)
	{
		now.menu_title = filing.path, now.menu_rows = FILE_ROWS;
		snprintf(put_words, sizeof(put_words), work_taken() ? "%d in hand" : "nothing", work_taken());
		rows[FILE_PUT] = (pharos_row){ work_taken() && work_taken_what() == WORK_MOVE ? "move it here" : "copy it here", put_words, "what u took w copy or move" };
		rows[FILE_COPY] = (pharos_row){ "copy", 0, "take it, go somewhere, put it there" };
		rows[FILE_MOVE] = (pharos_row){ "move", 0, "the same, but it goes away here" };
		rows[FILE_RENAME] = (pharos_row){ "rename", 0, 0 };
		rows[FILE_FOLDER] = (pharos_row){ "new folder", 0, 0 };
		rows[FILE_DELETE] = (pharos_row){ "delete", 0, "it asks first" };
		rows[FILE_ALL] = (pharos_row){ filing.marked ? "mark nothing" : "mark everything", 0, 0 };
		rows[FILE_START] = (pharos_row){ "start it", 0, "an xbe, or the default.xbe of a folder" };
		rows[FILE_STOP] = (pharos_row){ "stop the work", working.running ? "busy" : 0, 0 };
		rows[FILE_LEAVE] = (pharos_row){ "back to the games", 0, 0 };
	}
	else
	{
		now.menu_title = one ? one->name : "", now.menu_rows = GAME_ROWS;
		rows[GAME_START] = (pharos_row){ "start it", 0, 0 };
		rows[GAME_MODS] = (pharos_row){ "mods", 0, "dx, patches n trainers" };
		rows[GAME_FAVOURITE] = (pharos_row){ "favourite", one && one->favourite ? "yes" : "no", 0 };
		rows[GAME_ART] = (pharos_row){ "its pictures", 0, 0 };
		rows[GAME_FILES] = (pharos_row){ "its folder", 0, "to copy, move or delete it" };
		rows[GAME_SAVES] = (pharos_row){ "its saves", 0, "to back em up, or delete em" };
	}
}

static void open_menu(int which)
{
	menu_which = which;
	now.menu_row = 0;
	fill_menu();
}

static void (*when_yes)(void);
static DWORD ask_since;	/* one that comes up by itself: the buttons count a moment later. 0: somebody pressed for it */
static void open_store(void);

static void ask(const char *title, const char *words, void (*yes)(void))
{
	static char kept[2][160];

	snprintf(kept[0], sizeof(kept[0]), "%s", title);
	snprintf(kept[1], sizeof(kept[1]), "%s", words);
	now.ask = kept[0], now.ask_words = kept[1];
	when_yes = yes;
	ask_since = 0;
}

static void press_ask(int button)
{
	if (button != SDL_CONTROLLER_BUTTON_A && button != SDL_CONTROLLER_BUTTON_B)
		return;
	if (ask_since && GetTickCount() - ask_since < 700)
		return;
	now.ask = 0;
	if (button == SDL_CONTROLLER_BUTTON_A)
		when_yes();
}

/* ---------- the files */

static const char *files_drives(void)
{
	static char all[DRIVES + 4];

	/* R: is the disc, when there is one in it that this xbox can read */
	if (!nxIsDriveMounted('R'))
		nxMountDrive('R', "\\Device\\CdRom0\\");
	snprintf(all, sizeof(all), "%s%s", ftp_drives, what_is("R:\\") == 2 ? "R" : "");
	return all;
}

static void show_files(const char *path, const char *pick)
{
	if (!path[0])
		manager_drives(&filing, files_drives(), pick);
	else if (!manager_open(&filing, path, pick))
	{
		notice("that folder does not open");
		if (!now.files)
			manager_drives(&filing, files_drives(), 0);
	}
	if (filing.full)
		notice("theres more in here than it can show");
	now.files = &filing;
}

/* can anything in this folder be changed? It says why not */
static int may_change(const char *folder)
{
	if (!folder[0])
		notice("go into a drive first");
	else if (folder[0] == 'C' && !set.open_c)
		notice("C: is locked, the settings open it");
	else if (folder[0] == 'R')
		notice("a disc stays like it is");
	else if (working.running)
		notice("one thing at a time, its still busy");
	else
		return 1;
	return 0;
}

static int worker(void *unused)
{
	(void)unused;
	work_run();
	return 0;
}

static void go(const char *to)
{
	if (!work_ready(to))
	{
		notice(working.trouble[0] ? working.trouble : "nothing to do");
		return;
	}
	if (!SDL_CreateThread(worker, "worker", NULL))
		work_run();
}

static void go_delete(void) { go(0); }

enum { INPUT_RENAME, INPUT_FOLDER, INPUT_PASSWORD, INPUT_STORE };
static void search_store(const char *words);
static int input_what;

static void ask_input(int what, const char *title, const char *start_with)
{
	input_what = what;
	snprintf(input, sizeof(input), "%s", start_with);
	now.input = input, now.input_for = title;
	now.typing = 1, now.keys = now.key = 0;
}

static void typed(void)
{
	char from[PATH_SIZE], to[PATH_SIZE], name[INPUT_SIZE];
	const char *wrong;

	now.input = 0;
	strcpy(name, input);
	if (input_what == INPUT_STORE)
	{
		search_store(name);
		return;
	}
	if (input_what == INPUT_PASSWORD)
	{
		if (!name[0] || strlen(name) >= sizeof(set.password))
		{
			notice("1 to 31 letters");
			return;
		}
		strcpy(set.password, name);
		ftp_password(name);
		save_settings();
		fill_menu();
		return;
	}
	if ((wrong = manager_name(name)))
	{
		notice(wrong);
		return;
	}
	if (!manager_join(to, filing.path, name))
	{
		notice("the path gets too long for the xbox");
		return;
	}
	if (input_what == INPUT_FOLDER)
	{
		if (what_is(to) || !folder_make(to))
		{
			notice(what_is(to) ? "theres one w that name already" : "could not make it");
			return;
		}
	}
	else
	{
		if (!manager_join(from, filing.path, filing.list[filing.row].name) || !strcmp(from, to))
			return;
		/* (only other big n small letters is the same file) */
		if ((_stricmp(from, to) && what_is(to)) || !MoveFileA(from, to))
		{
			notice(what_is(to) ? "theres one w that name already" : "could not rename it");
			return;
		}
	}
	show_files(filing.path, name);
}

static void start_file(void)
{
	char path[PATH_SIZE + 20], device[PATH_SIZE + 60];
	const entry *one = &filing.list[filing.row];

	if (!filing.path[0] || !filing.count)
		return;
	snprintf(path, sizeof(path), one->folder ? "%s\\%s\\default.xbe" : "%s\\%s", filing.path, one->name);
	if (!is_xbe(path))
		notice(one->folder ? "theres no default.xbe in it" : "that is nothing to start");
	else if (filing.path[0] != 'R' && may_leave() && device_path(path, device, sizeof(device)))
	{
		black();
		XLaunchXBE(device);
		notice("the xbox did not want to start that one");
	}
}

static void press_files(int button)
{
	char path[PATH_SIZE], up[PATH_SIZE];
	const char *name;
	entry *one = &filing.list[filing.row];

	switch (button)
	{
	case SDL_CONTROLLER_BUTTON_DPAD_UP:
	case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
		if (filing.count)
			filing.row = (filing.row + (button == SDL_CONTROLLER_BUTTON_DPAD_UP ? filing.count - 1 : 1)) % filing.count;
		break;
	case SDL_CONTROLLER_BUTTON_DPAD_LEFT: filing.row = filing.row > PHAROS_ROWS ? filing.row - PHAROS_ROWS : 0; break;
	case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
		filing.row += PHAROS_ROWS;
		filing.row = filing.row < filing.count ? filing.row : filing.count ? filing.count - 1 : 0;
		break;
	case SDL_CONTROLLER_BUTTON_A:
		if (!filing.count)
			break;
		if (!one->folder)
			start_file();
		else if (!filing.path[0])
		{
			snprintf(path, sizeof(path), "%s", one->name);
			show_files(path, 0);
		}
		else if (manager_join(path, filing.path, one->name))
			show_files(path, 0);
		break;
	case SDL_CONTROLLER_BUTTON_B:
		if (!filing.path[0])
		{
			now.files = 0;
			break;
		}
		strcpy(path, filing.path);
		manager_split(path, up, &name);
		show_files(up, name);
		break;
	case SDL_CONTROLLER_BUTTON_X:
		if (!filing.count || !filing.path[0])
			break;
		one->marked ^= 1;
		filing.marked += one->marked ? 1 : -1;
		if (filing.row < filing.count - 1)
			filing.row++;
		break;
	case SDL_CONTROLLER_BUTTON_START: open_menu(MENU_FILES); break;
	}
}

/* everything on X: Y: n Z:. One after the other, the work is one folder at a time */
static int cleaner(void *unused)
{
	static manager all;
	static const char letters[] = "XYZ";
	char device[40], root[3] = "X:";
	int i, k, good = 1;

	(void)unused;
	for (i = 0; i < 3; i++)
	{
		int mine = !nxIsDriveMounted(letters[i]);

		snprintf(device, sizeof(device), "\\Device\\Harddisk0\\Partition%d\\", 3 + i);
		if (mine && !nxMountDrive(letters[i], device))
			continue;
		root[0] = letters[i];
		if (manager_open(&all, root, 0) && all.count)
		{
			for (k = 0; k < all.count; k++)
				all.list[k].marked = 1;
			all.marked = all.count;
			if (work_take(&all, WORK_DELETE) && work_ready(0))
			{
				work_run();
				good &= working.good;
				if (!working.good)
					break;
			}
		}
		if (mine)
			nxUnmountDrive(letters[i]);
	}
	working.good = good;
	working.done = 1;
	return 0;
}

static void go_clean(void)
{
	if (working.running)
		notice("one thing at a time, its still busy");
	else if (!SDL_CreateThread(cleaner, "cleaner", NULL))
		cleaner(0);
}

/* ---------- a newer pharos. It gets it by itself, n asks before it puts it in */

static int renew_tries, renew_later;	/* later: it asked, once for every start is enough */
static DWORD renew_time;

static void renew_yes(void)
{
	char self[PATH_SIZE];

	if (mods.busy || shopping.busy || !may_leave())
	{
		if (mods.busy || shopping.busy)
			notice("one thing at a time, its still busy");
		renew_later = 0;
		return;
	}
	notice("puttin the new one in, leave it on");
	pharos_draw(&now, GetTickCount());
	show();
	if (!update_take_self("D:"))
	{
		notice("that did not work. the one u have stays");
		return;
	}
	snprintf(self, sizeof(self), "%.*s", (int)XeImageFileName->Length, XeImageFileName->Buffer);
	black();
	XLaunchXBE(self);
	HalReturnToFirmware(HalRebootRoutine);
}

static void renew_now(void)
{
#ifndef DEV
	char words[100];

	if (!set.update || !drives_ready || leaving)
		return;
	/* (some seconds after the start, n when nobody answered 2 more times) */
	if (!net_there)
		renew_time = GetTickCount();
	else if (!renewal.busy && !renewal.answered && !renewal.ready && renew_tries < 3
		&& GetTickCount() - renew_time > (renew_tries ? 60000 : 5000))
	{
		renew_time = GetTickCount();
		renew_tries += renewal_look(VERSION);
	}
	if (!renewal.ready || renewal.busy || renew_later || now.ask || now.menu || now.files || now.gallery || now.store || now.store_page
		|| now.typing || now.looking || now.saver || now.ftp_busy || mods.busy || shopping.busy || working.running)
		return;
	renew_later = 1;
	snprintf(words, sizeof(words), "pharos %s is here", renewal.version);
	ask(words, "put it in now? it starts again right after. later is fine too, it asks at the next start", renew_yes);
	ask_since = GetTickCount();
#endif
}

/* ---------- what the lines do. way: 1 or -1 */

static void set_line(int way, int pressed)
{
	static const int saver_steps[] = { 0, 1, 3, 5, 10, 20, 30, 60 };
	int i, count = sizeof(saver_steps) / sizeof(saver_steps[0]), at = 0;

	switch (now.menu_row)
	{
	case SET_SKIN: next_skin(way); break;
	case SET_SAVER:
		for (i = 0; i < count; i++)
			if (set.saver >= saver_steps[i])
				at = i;
		set.saver = saver_steps[(at + way + count) % count];
		break;
	case SET_ART:
		set.art ^= 1;
		/* (it comes again, with or without) */
		shelf_card[shown_card].folder[0] = 0;
		break;
	case SET_GET:
		set.get_art ^= 1;
		art_asked = set.get_art;
		memset(art_tried, 0, sizeof(art_tried));
		if (!set.get_art)
			artist_stop(0);
		if (set.get_art && !net_there)
			notice("it begins when the network is there");
		break;
	case SET_FILM:
		set.film = (set.film + way + FILM_WAYS) % FILM_WAYS;
		if (set.film && !film_list)
			films_now(0);
		shelf_card[shown_card].folder[0] = 0;
		break;
	case SET_FTP: set.ftp ^= 1; ftp_open(set.ftp); break;
	case SET_LOCK: set.open_c ^= 1; ftp_lock(set.open_c ? "" : "C"); break;
	case SET_UPDATE:
		set.update ^= 1;
		renew_tries = renew_later = 0;
		break;
	case SET_CLOCK: set.net_clock ^= 1; break;
	case SET_ZONE:
		at = (set.zone == ZONE_OF_XBOX ? console_zone() : set.zone) + way * 30;
		set.zone = at > 14 * 60 ? -12 * 60 : at < -12 * 60 ? 14 * 60 : at;
		break;
	case SET_FAN:
		at = set.fan ? set.fan / 10 : 1;
		at += way;
		set.fan = at < 2 ? way < 0 && !set.fan ? 100 : 0 : at > 10 ? 0 : at * 10;
		got_hot = 0;
		console_fan(set.fan);
		break;
	case SET_LIGHT: set.light = (set.light + way + LIGHTS) % LIGHTS; console_light(set.light); break;
	default:
		if (!pressed)
			return;
		if (now.menu_row == SET_PASSWORD)
			ask_input(INPUT_PASSWORD, "the new ftp password", set.password);
		else if (now.menu_row == SET_EEPROM)
			notice(console_eeprom(EEPROM_FILE) ? "its in eeprom.bin, next to pharos" : "that did not work, try again");
		else if (now.menu_row == SET_CACHES)
			ask("clear the caches?", "everything on X: Y: n Z: goes. saves n games r somewhere else, they stay", go_clean);
		return;
	}
	save_settings();
}

static void start_disc(void)
{
	files_drives();
	if (!file_exists("R:\\default.xbe"))
		notice("theres no xbox game in the drive");
	else if (may_leave())
	{
		black();
		XLaunchXBE("\\Device\\CdRom0\\default.xbe");
		notice("the xbox did not want to start that one");
	}
}

static void do_main(void)
{
	/* (never while the drives wake up, that can end in error 21) */
	if (!drives_ready && now.menu_row != MAIN_SETTINGS)
	{
		notice("one sec, the drives r still waking up");
		return;
	}
	switch (now.menu_row)
	{
	case MAIN_LOOK: now.menu = 0; look(); break;
	case MAIN_FILES: now.menu = 0; show_files("", 0); break;
	case MAIN_STORE: open_store(); break;
	case MAIN_SETTINGS: open_menu(MENU_SETTINGS); break;
	case MAIN_HARBOR:
		open_menu(MENU_HARBOR);
		break;
	case MAIN_RANDOM:
		now.menu = 0;
		if (here->shown_count)
			now.row = (int)((GetTickCount() * 2654435761u >> 8) % here->shown_count);
		break;
	case MAIN_DISC: start_disc(); break;
	case MAIN_RESTART:
		if (!may_leave())
			break;
		black();
		HalReturnToFirmware(HalRebootRoutine);
		break;
	case MAIN_OFF:
		if (!may_leave())
			break;
		black();
		HalInitiateShutdown();
		for (;;)
			Sleep(1000);
	}
}

static void do_file(void)
{
	char words[160];
	int i, count;

	now.menu = 0;
	switch (now.menu_row)
	{
	case FILE_PUT:
		if (!work_taken())
			notice("take something first, w copy or move");
		else if (may_change(filing.path))
			go(filing.path);
		break;
	case FILE_COPY:
	case FILE_MOVE:
		if (now.menu_row == FILE_MOVE && !may_change(filing.path))
			break;
		if (!work_take(&filing, now.menu_row == FILE_MOVE ? WORK_MOVE : WORK_COPY))
			notice("theres nothing to take");
		break;
	case FILE_RENAME:
		if (filing.count && may_change(filing.path))
			ask_input(INPUT_RENAME, "the new name", filing.list[filing.row].name);
		break;
	case FILE_FOLDER:
		if (may_change(filing.path))
			ask_input(INPUT_FOLDER, "the name of the folder", "");
		break;
	case FILE_DELETE:
		if (!may_change(filing.path))
			break;
		if (!(count = work_take(&filing, WORK_DELETE)))
			break;
		if (count == 1)
		{
			for (i = 0; filing.marked && i < filing.count && !filing.list[i].marked; i++)
				;
			i = filing.marked ? i : filing.row;
			snprintf(words, sizeof(words), "%s on %.2s%s", filing.list[i].name, filing.path, filing.list[i].folder ? ", n all thats in it" : "");
		}
		else
			snprintf(words, sizeof(words), "%d things in %s, n all thats in them", count, filing.path);
		ask("delete it for good?", words, go_delete);
		break;
	case FILE_ALL:
		if (!filing.path[0])
			break;
		count = !filing.marked;
		for (i = 0; i < filing.count; i++)
			filing.list[i].marked = count;
		filing.marked = count ? filing.count : 0;
		break;
	case FILE_START: start_file(); break;
	case FILE_STOP: working.stop = 1; break;
	case FILE_LEAVE: now.files = 0; break;
	}
}

static void open_mods(int update)
{
	const program *one = picked();

	if (!one || !mods_go(MODS_OPEN, one->folder, one->name, update))
		return;
	mods_update = update;
	mods_sure = 0;
	open_menu(MENU_MODS);
}

static void do_mods(void)
{
	int what = mods_line[now.menu_row];
	const program *one = picked();

	mods_sure = 0;
	if (what < PATCH_ROWS)
	{
		if (what >= mods_sheet.rows || mods_sheet.row[what].out)
			notice("thats for another version of the game");
		else
			patches_turn(&mods_sheet, what);
	}
	else if (what == MODS_OTHER)
		open_mods(!mods_update);
	else if (what == MODS_PUT)
	{
		if (!mods_changed())
			notice("its like that already");
		else if (one && may_change(one->folder))
			mods_go(MODS_APPLY, 0, 0, 0);
	}
	else if (!net_there)
		notice(now.trouble ? now.trouble : "no network");
	else
		mods_go(what == MODS_GET ? MODS_JAY : MODS_NEWER, 0, 0, 0);
}

static void do_game(void)
{
	program *one = (program *)picked();
	char folder[PATH_SIZE], path[PATH_SIZE];
	const char *name;

	now.menu = 0;
	if (!one)
		return;
	if (!drives_ready)
	{
		notice("one sec, the drives r still waking up");
		return;
	}
	switch (now.menu_row)
	{
	case GAME_START: start(); break;
	case GAME_MODS:
		if (one->kind == KIND_EMULATOR || now.inside)
			notice("thats for xbox games");
		else if (may_change(one->folder))
			open_mods(0);
		break;
	case GAME_FAVOURITE:
		one->favourite ^= 1;
		library_save_marks(here, marks_file);
		if (now.shelf == SHELF_FAVOURITES)
			refresh();
		break;
	case GAME_ART:
		find_pages(one->folder);
		now.gallery = 1;
		turn_page(0);
		break;
	case GAME_FILES:
		strcpy(path, one->folder);
		manager_split(path, folder, &name);
		show_files(folder, name);
		break;
	case GAME_SAVES:
		snprintf(path, sizeof(path), "%s\\default.xbe", one->folder);
		snprintf(folder, sizeof(folder), "E:\\UDATA\\%08x", (unsigned)title_id(path));
		if (what_is(folder) == 2)
			show_files(folder, 0);
		else
			notice("it has no saves yet");
		break;
	}
}

/* ---------- the store. shopping.c gets everything, here it is only asked for */

static int store_kind = -1;
static char store_search[INPUT_SIZE], store_title[60], store_drive[32];

static void show_store(void)
{
	const char *kind = store_kind == -1 ? "everything" : store_kind == -2 ? "on this xbox" : shopping.all->kind[store_kind];

	shop_show(shopping.all, store_kind, store_search);
	snprintf(store_title, sizeof(store_title), store_search[0] ? "%s: \"%.30s\"" : "%s", kind, store_search);
	now.store = shopping.all;
	now.store_title = store_title;
	if (now.store_row >= shopping.all->shown_count)
		now.store_row = shopping.all->shown_count ? shopping.all->shown_count - 1 : 0;
}

static void search_store(const char *words)
{
	snprintf(store_search, sizeof(store_search), "%s", words);
	now.store_row = 0;
	show_store();
}

static void drive_line(void)
{
	unsigned mb = shopping.drives ? shopping.on[shopping.drive].megabytes : 0;

	snprintf(store_drive, sizeof(store_drive), "%c: %u %s free", shopping.drives ? shopping.on[shopping.drive].letter : 'E', mb < 10240 ? mb : mb / 1024, mb < 10240 ? "MB" : "GB");
}

static void open_store(void)
{
	if (shopping.all)
	{
		now.store_page = 0;
		show_store();
	}
	else if (!net_there)
		notice(now.trouble && now.trouble[0] ? now.trouble : "no network");
	else
		shopping_go(SHOPPING_LIST, 0, 0);
}

/* what was put on a drive is on the shelf at once, without going over all of them again */
static void shelve(const char *folder)
{
	char name[PATH_SIZE], where[PATH_SIZE], path[PATH_SIZE];
	const char *last, *place;
	int kind;

	if (drive_program(folder))
		return;
	stop_checking = 1;
	while (checking)
		Sleep(1);
	strcpy(path, folder);
	manager_split(path, where, &last);
	library_name(name, sizeof(name), last);
	place = where + 3;
	kind = !strcmp(place, "Games") ? KIND_GAME : !strcmp(place, "Emulators") ? KIND_EMULATOR : KIND_APP;
	library_add(&drives_have, folder, name, kind);
	library_finish(&drives_have);
	library_load_marks(&drives_have, MARKS_FILE);
	if (looked_all || file_exists(LIST_FILE))
		library_save(&drives_have, LIST_FILE);
	library_show(&drives_have, here == &drives_have ? now.shelf : outside.shelf, here == &drives_have ? now.search : outside.search);
	if (now.row >= here->shown_count)
		now.row = here->shown_count ? here->shown_count - 1 : 0;
}

/* once for every picture: what its thread is at, n what came of it */
static void store_now(void)
{
	if (shopping.busy)
	{
		now.doing = shopping.stop ? "stopping" : shopping.step;
		now.doing_what = shopping.name, now.doing_percent = shopping.percent, now.doing_stop = shopping.can_stop && !shopping.stop;
	}
	if (!shopping.done || shopping.busy)
		return;
	shopping.done = 0;
	if (shopping.what == SHOPPING_LIST && shopping.good)
	{
		store_kind = -1;
		store_search[0] = 0;
		now.store_row = now.store_page = 0;
		show_store();
	}
	else if (shopping.what == SHOPPING_OPEN && shopping.good)
	{
		now.store_page = 1;
		now.skip = 0;
		now.store_one = &shopping.one;
		now.store_folder = shopping.folder;
		now.store_drive = store_drive;
		drive_line();
		now.big_wide = 0;
		if (shopping.cover[0])
		{
			SDL_LockMutex(lock);
			snprintf(big_path, sizeof(big_path), "%s", shopping.cover);
			big_most_wide = ART_WIDE, big_most_high = ART_HIGH;
			big_wanted++;
			SDL_UnlockMutex(lock);
			SDL_SemPost(wanted_now);
		}
	}
	else if (shopping.what == SHOPPING_GET && shopping.good)
		shelve(shopping.folder);
	if (shopping.words[0])
		notice(shopping.words);
}

static void before_store_start(void)
{
	program *one = drive_program(shopping.folder);

	if (!one)
		return;
	library_played(&drives_have, one - drives_have.list);
	library_save_marks(&drives_have, MARKS_FILE);
}

static void press_store(int button)
{
	shop *all = shopping.all;
	int count = all->shown_count, c, picked_one = count ? all->shown[now.store_row] : 0;

	if (now.store_page)
	{
		const shop_app *app = &all->list[picked_one];
		int can_get = !shopping.one.refuse[0], in = shopping.folder[0] != 0;

		switch (button)
		{
		case SDL_CONTROLLER_BUTTON_B:
			now.store_page = 0;
			/* (on the shelf of what is here it can be a new one) */
			if (store_kind == -2)
				show_store();
			break;
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN: now.skip += pharos_more ? 3 : 0; break;
		case SDL_CONTROLLER_BUTTON_DPAD_UP: now.skip = now.skip > 3 ? now.skip - 3 : 0; break;
		case SDL_CONTROLLER_BUTTON_A:
			if (in)
			{
				if (may_leave())
					start_folder(shopping.folder, before_store_start);
			}
			else if (can_get)
				shopping_go(SHOPPING_GET, picked_one, 0);
			break;
		case SDL_CONTROLLER_BUTTON_X:
			if (!in && can_get)
			{
				shopping_pick(1);
				drive_line();
			}
			else if (in && can_get && app->here == SHOP_OLD)
				shopping_go(SHOPPING_GET, picked_one, 0);
			break;
		}
		return;
	}
	switch (button)
	{
	case SDL_CONTROLLER_BUTTON_DPAD_UP: if (count) now.store_row = (now.store_row + count - 1) % count; break;
	case SDL_CONTROLLER_BUTTON_DPAD_DOWN: if (count) now.store_row = (now.store_row + 1) % count; break;
	case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
	case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
	case SDL_CONTROLLER_BUTTON_X:
		/* everything, each kind, n what is on here: round n round */
		c = store_kind == -2 ? all->kinds + 1 : store_kind + 1;
		c = (c + (button == SDL_CONTROLLER_BUTTON_DPAD_LEFT ? all->kinds + 1 : 1)) % (all->kinds + 2);
		store_kind = c == all->kinds + 1 ? -2 : c - 1;
		now.store_row = 0;
		show_store();
		break;
	case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
		if (!count)
			break;
		c = tolower((unsigned char)all->list[picked_one].name[0]);
		while (now.store_row < count && tolower((unsigned char)all->list[all->shown[now.store_row]].name[0]) == c)
			now.store_row++;
		now.store_row %= count;
		break;
	case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: ask_input(INPUT_STORE, "a name, or who made it", store_search); break;
	case SDL_CONTROLLER_BUTTON_A:
		if (!count)
			break;
		if (!net_there)
			notice(now.trouble && now.trouble[0] ? now.trouble : "no network");
		else
			shopping_go(SHOPPING_OPEN, picked_one, 1);
		break;
	case SDL_CONTROLLER_BUTTON_B:
		if (store_search[0])
			search_store("");
		else
			now.store = 0;
		break;
	case SDL_CONTROLLER_BUTTON_START: now.store = 0; now.menu = 0; break;
	}
}

static void press_menu(int button)
{
	int way = button == SDL_CONTROLLER_BUTTON_DPAD_LEFT ? -1 : 1;

	switch (button)
	{
	case SDL_CONTROLLER_BUTTON_DPAD_UP: now.menu_row = (now.menu_row + now.menu_rows - 1) % now.menu_rows; break;
	case SDL_CONTROLLER_BUTTON_DPAD_DOWN: now.menu_row = (now.menu_row + 1) % now.menu_rows; break;
	case SDL_CONTROLLER_BUTTON_START: now.menu = 0; return;
	case SDL_CONTROLLER_BUTTON_BACK: now.menu = 0; return;
	case SDL_CONTROLLER_BUTTON_B:
		if (menu_which == MENU_SETTINGS)
		{
			open_menu(MENU_MAIN);
			now.menu_row = MAIN_SETTINGS;
		}
		else if (menu_which == MENU_MODS)
		{
			if (mods_changed() && mods_sheet.fit && !mods_sure)
			{
				mods_sure = 1;
				notice("its not in yet. B again to leave it");
				return;
			}
			open_menu(MENU_GAME);
			now.menu_row = GAME_MODS;
		}
		else if (menu_which == MENU_HARBOR)
		{
			open_menu(MENU_MAIN);
			now.menu_row = MAIN_HARBOR;
		}
		else
			now.menu = 0;
		return;
	case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
	case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
	case SDL_CONTROLLER_BUTTON_A:
		if (menu_which == MENU_SETTINGS)
			set_line(way, button == SDL_CONTROLLER_BUTTON_A);
		else if (button != SDL_CONTROLLER_BUTTON_A)
			break;
		else if (menu_which == MENU_MAIN)
			do_main();
		else if (menu_which == MENU_FILES)
			do_file();
		else if (menu_which == MENU_MODS)
			do_mods();
		else if (menu_which == MENU_HARBOR)
			do_harbor();
		else
			do_game();
		break;
	}
	if (now.menu)
		fill_menu();
}

/* once for every picture: harbor starts when E: is there, n says what is new */
static void harbor_now(void)
{
	static int started, was;
	static char code[20];
	char words[HERE_NEWS];
	const here_seen *seen = &harbor.seen;

	if (!drives_ready)
		return;
	if (!started)
	{
		harbor_look();
		harbor_start("pharos", VERSION, harbor_network);
		started = 1;
	}
	harbor_get(&harbor);
	if (harbor.step == HARBOR_FAILED && was != HARBOR_FAILED)
		notice(harbor.words);
	else if (!now.notice[0] && !now.saver && harbor_news(words, sizeof(words)))
		notice(words);
	was = harbor.step;
	now.code = 0;
	if (!now.menu || menu_which != MENU_HARBOR)
		return;
	if (harbor.step == HARBOR_CODE)
	{
		snprintf(code, sizeof(code), "%.3s %s", harbor.code, harbor.code + 3);
		now.code_title = "xboxhomebrew.store/account";
		now.code_words = "on ur phone or pc: sign in there n type this in. its good for ten minutes";
		now.code = code;
	}
	else if (harbor.step == HARBOR_IDLE && seen->discord == DISCORD_CODE)
	{
		snprintf(code, sizeof(code), seen->by_bot ? "%.3s %s" : "%s%s", seen->code, seen->by_bot ? seen->code + 3 : "");
		now.code_title = seen->by_bot ? "our discord server" : "discord.com/activate";
		now.code_words = seen->by_bot ? "type /link there, w this as the code. its good for ten minutes" : "on ur phone or pc: type this in n say yes. then discord shows when ur on";
		now.code = code;
	}
	fill_menu();
}

static DWORD touched;

/* once for every picture: what went on by itself */
static void tick(void)
{
	static char login[60];
	static DWORD clocked;
	DWORD time = GetTickCount();

	harbor_now();
	renew_now();
	now.waiting = work_taken(), now.waiting_move = work_taken_what() == WORK_MOVE;
	now.job = working.running ? &working : 0;
	snprintf(login, sizeof(login), "xbox n %s", set.password);
	now.login = login;
	if (time - clocked >= 1000)
	{
		clocked = time;
		console_clock(now.clock, sizeof(now.clock), set.zone == ZONE_OF_XBOX ? console_zone() : set.zone);
	}
	now.doing = mods.busy ? mods.stop ? "stopping" : mods.step : 0;
	now.doing_what = mods.name, now.doing_percent = mods.percent, now.doing_stop = mods.can_stop && !mods.stop;
	store_now();
	if (mods.done && !mods.busy)
	{
		mods.done = 0;
		if (now.menu && menu_which == MENU_MODS)
		{
			if (mods.what == MODS_OPEN || mods.what == MODS_JAY)
				now.menu_row = 0;
			fill_menu();
			if (mods.words[0])
				notice(mods.words);
			else if (mods.what == MODS_OPEN && !mods_sheet.fit)
				notice(mods_sheet.rows ? "theres some, but for another version" : "theres nothing for this one yet");
		}
	}
	if (working.done && !working.running)
	{
		char words[80];

		working.done = 0;
		if (working.good)
			snprintf(words, sizeof(words), "done, %u things", (unsigned)working.files);
		else
			snprintf(words, sizeof(words), "%s", working.trouble[0] ? working.trouble : "stopped");
		notice(words);
		if (now.files)
		{
			char name[60];

			snprintf(name, sizeof(name), "%s", filing.count ? filing.list[filing.row].name : "");
			show_files(filing.path, name);
		}
	}
	if (skin_changed)
		wear();
	if (got_hot == 1)
	{
		got_hot = 2;
		set.fan = 0;
		notice("it got too hot, the fan is on auto again");
	}
	if (set.saver && !now.saver && !now.looking && !working.running && !mods.busy && !shopping.busy && time - touched > (DWORD)set.saver * 60000)
		now.saver = 1;
}

/* what somebody asked for by ftp */
static void take_wish(void)
{
	char path[PATH_SIZE + 20], device[PATH_SIZE + 60];
	int what;

	if (!drives_ready || mods.busy || shopping.busy || !(what = ftp_wish(path, sizeof(path))))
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
	harbor_touch();
	if (mods.busy)
	{
		if (button == SDL_CONTROLLER_BUTTON_B)
			mods.stop = 1;
		return;
	}
	if (shopping.busy)
	{
		if (button == SDL_CONTROLLER_BUTTON_B && shopping.can_stop)
			shopping.stop = 1;
		return;
	}
	now.notice[0] = 0;
	if (now.ask)
	{
		press_ask(button);
		return;
	}
	if (now.code)
	{
		if (button == SDL_CONTROLLER_BUTTON_B)
			stop_code();
		return;
	}
	if (now.gallery)
	{
		press_gallery(button);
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
		case SDL_CONTROLLER_BUTTON_Y: now.keys = now.input ? (now.keys + 1) % KEY_SETS : 0; break;
		case SDL_CONTROLLER_BUTTON_X: type(keys - 1); break;
		case SDL_CONTROLLER_BUTTON_START:
			now.typing = 0;
			if (now.input)
				typed();
			break;
		case SDL_CONTROLLER_BUTTON_B:
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: now.typing = 0; now.input = 0; break;
		}
		return;
	}
	if (now.store)
	{
		press_store(button);
		return;
	}
	if (now.menu)
	{
		press_menu(button);
		return;
	}
	if (now.files)
	{
		press_files(button);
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
	case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: now.typing = 1; now.input = 0; now.keys = 0; break;
	case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: now.row = library_letter(here, now.row, 1); break;
	case SDL_CONTROLLER_BUTTON_START:
		if (now.inside)
		{
			if (may_leave())
				start_folder(inside.folder, mark_emulator);
		}
		else
			open_menu(MENU_MAIN);
		break;
	case SDL_CONTROLLER_BUTTON_BACK:
		if (picked())
			open_menu(MENU_GAME);
		break;
	}
}

/* 0: that button only woke it up */
static DWORD touched;
static int awake(void)
{
	int slept = now.saver;

	touched = GetTickCount();
	now.saver = 0;
	return !slept;
}

static void take_buttons(void)
{
	static int held = -1;
	static DWORD next;
	SDL_Event event;
	int button;

	while ((button = remote_button()) >= 0)
		if (awake())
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
			if (!awake())
				continue;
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

	int *row = now.store ? &now.store_row : &now.row, count = now.store ? now.store->shown_count : here->shown_count;

	if (now.looking || now.gallery || (now.menu && !now.store) || now.files || now.ask || now.store_page || shopping.busy || !count || left == right)
	{
		way = 0;
		return;
	}
	awake();
	if (way != right - left)
	{
		way = right - left;
		since = time;
	}
	else if (time - last < 50)
		return;
	last = time;
	step = time - since < 700 ? 1 : time - since < 1800 ? 4 : 12;
	*row += way * step;
	*row = *row < 0 ? 0 : *row >= count ? count - 1 : *row;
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
#ifdef DEV
	file_move(LEAVE_FILE, "D:\\leave.old");
#endif
	trail(START_FILE, "started");
	load_settings();
	screen_start();
	pads_start();
	trail(START_FILE, "screen n pads");
	remote_quiet(quiet);
	remote_busy(1);
	SDL_CreateThread(mounter, "mounter", NULL);
	IMG_Init(IMG_INIT_JPG | IMG_INIT_PNG);
	lock = SDL_CreateMutex();
	wanted_now = SDL_CreateSemaphore(0);
	film_lock = SDL_CreateMutex();
	SDL_CreateThread(watcher, "watcher", NULL);
	SDL_CreateThread(librarian, "librarian", NULL);
	if (library_load(here, LIST_FILE))
	{
		library_load_marks(here, MARKS_FILE);
		films_now(0);
	}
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
		tick();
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
		facts_now();
		film_now();
		art_now();
		/* (nothing writes in big while it shows: a new one is only wanted after big_wide is 0) */
		if (((now.gallery && now.pages && !now.reading) || (now.store_page && shopping.cover[0])) && !now.big_wide && big_done == big_wanted)
			now.big = big, now.big_wide = big_wide, now.big_high = big_high;
#ifdef DEV
		extern uint64_t paint_ticks;
		extern uint32_t paints;
		uint64_t begin = KeQueryPerformanceCounter();
#endif
		pharos_draw(&now, GetTickCount());
		show();
#ifdef DEV
		paint_ticks += KeQueryPerformanceCounter() - begin;
		paints++;
#endif
		remote_painted();
		XVideoWaitForVBlank();
		leave_time();
	}
	quiet();
	XReboot();
	return 0;
}

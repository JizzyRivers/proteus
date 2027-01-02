/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

MAIN.C: the launcher on the Xbox (nxdk): finds the games that have a recomp,
builds the custom version next to the player's own, starts either one.
screens.c has what it looks like.

Built with TEST_GAME (build.sh test) it first puts the made-up games from
test/testgame on E:, so all of it can be tried without a real game. */

#include "draw.h"
#include "linking.h"
#include "newest.h"
#include "recomp.h"
#include "pads.h"
#include "remote.h"
#include "screens.h"
#include "shopping.h"
#include "sound.h"
#include "tune.h"
#include "update.h"

#include <SDL.h>
#include <hal/video.h>
#include <hal/xbox.h>
#include <nxdk/mount.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>

#ifdef DEV
#define VERSION "99"	/* (never gets itself a new one) */
#else
#define VERSION "0.9.10"
#endif

/* what it found the last time (cannot be written on a disc: then it looks every time) */
#define FOUND_FILE "D:\\found.txt"
#define GOT_FILE "E:\\proteus.tmp"
#define TRIGGER 12000		/* of 32767 */
#define PATCH_GAMES_FILE "D:\\patchgames.txt"
/* it is there when the music is off */
#define STOCK_FILE "D:\\resting.txt"
#define MUTE_FILE "D:\\mute.txt"

/* where it is, for games that want an update (docs/FORMAT.md) */
#define WHERE_FOLDER "E:\\XboxHomebrew"
#define WHERE_FILE WHERE_FOLDER "\\proteus.txt"

/* a game found out that there is a newer one of it, n started him with this in the launch data */
typedef struct { char magic[8], path[256], play[48]; } update_note;
#define NOTE_MAGIC "PRUPDATE"
enum { NOTE_PATIENCE = 45000 };

enum { HOLD_TO_STOP = 1000 };

/* C is the dashboard's and X, Y, Z are caches: no games there. F and up only
exist on bigger drives */
static const struct { char letter; int partition; } drives[] =
{
	{ 'E', 1 }, { 'F', 6 }, { 'G', 7 }, { 'H', 8 }, { 'I', 9 }, { 'J', 10 }, { 'K', 11 },
	{ 'L', 12 }, { 'M', 13 }, { 'N', 14 }
};
enum { DRIVES = sizeof(drives) / sizeof(drives[0]) };

static recomp list[RECOMPS];
static recomp_install installs[INSTALLS];
static patch_game patch_games[PATCH_GAMES];
static patch_sheet sheet;
static extras_got got;
static places browser[2];		/* one on the screen, one to work in */
static int picked;
static view now = { .list = list, .installs = installs, .patch_game = patch_games, .version = VERSION, .grip = 1, .what = "" };
static int stopped, held, running = 1, kept_found;
static update_note note;		/* magic is there: get what is new, then back to that game */
static DWORD held_since;
static SDL_GameController *pad;

/* ---------- picture, and the music's button */

static uint8_t *buffers[2];

/* Not the buffer that comes with the mode: xemu takes it for a picture that the
console drew there while it started */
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

/* the tv goes over to it when it is done with the frame it is showing */
static void show(void)
{
	static int back = 1;

	memcpy(buffers[back], canvas, sizeof(canvas));
	XVideoFlushFB();
	/* (it wants the physical address) */
	XVideoSetFB((uint8_t *)((uint32_t)buffers[back] & 0x7FFFFFFF));
	back ^= 1;
}

static void mute(void)
{
	file mark;

	now.muted = !now.muted;
	sound_mute(now.muted);
	if (!now.muted)
		file_delete(MUTE_FILE);
	else if ((mark = file_create(MUTE_FILE)))
		file_close(mark);
}

/* ---------- buttons */

/* the next button pressed, -1 if none. The only place that takes events: the
controller plugged in while it is busy has to be noticed too. Y is for the
music wherever it is */
static int next_button(void)
{
	SDL_Event event;
	int sent = remote_button();

	if (sent == SDL_CONTROLLER_BUTTON_Y)
		mute();
	else if (sent >= 0)
		return sent;
	while (pads_ready() && SDL_PollEvent(&event))
	{
		if (event.type == SDL_CONTROLLERDEVICEADDED && !pad)
			pad = SDL_GameControllerOpen(event.cdevice.which);
		else if (event.type == SDL_CONTROLLERDEVICEREMOVED && pad)
		{
			SDL_GameControllerClose(pad);
			pad = NULL;
			held = 0;
		}
		else if (event.type == SDL_CONTROLLERBUTTONUP && event.cbutton.button == SDL_CONTROLLER_BUTTON_B)
			held = 0;
		else if (event.type == SDL_CONTROLLERBUTTONDOWN)
		{
			if (event.cbutton.button == SDL_CONTROLLER_BUTTON_Y)
			{
				mute();
				continue;
			}
			if (event.cbutton.button == SDL_CONTROLLER_BUTTON_B)
			{
				held = 1;
				held_since = GetTickCount();
			}
			return event.cbutton.button;
		}
	}
	return -1;
}

/* looking stops at once, unpacking only when B is held: his grip goes with it */
static int wants_to_stop(void)
{
	int button;

	while ((button = next_button()) >= 0)
		if (button == SDL_CONTROLLER_BUTTON_B && now.can_stop && now.screen == LOOKING)
			stopped = 1;
	now.grip = 1;
	if (held && now.can_stop && now.screen == WORKING)
	{
		DWORD time = GetTickCount() - held_since;

		if (time >= HOLD_TO_STOP)
			stopped = 1;
		now.grip = time >= HOLD_TO_STOP ? 0 : 1 - (float)time / HOLD_TO_STOP;
	}
	return stopped;
}

/* ---------- the painter: a thread of its own, that gets the time in which the
rest waits for the drive or for a button. So the picture never holds up the work */

static view shared;
static char shared_what[64];
static SDL_mutex *lock;
static SDL_Thread *painter;
static volatile int quit, given, painted;
static volatile DWORD painted_at;

static int paint(void *unused)
{
	static view mine;
	static char what[sizeof(shared_what)];
	DWORD start;
	int number;

	(void)unused;
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	while (!quit)
	{
		SDL_LockMutex(lock);
		mine = shared;
		memcpy(what, shared_what, sizeof(what));
		number = given;
		SDL_UnlockMutex(lock);
		mine.what = what;
		start = GetTickCount();
		screen_draw(&mine, start);
		show();
		remote_painted();
		painted_at = GetTickCount();
		painted = number;
		/* (at most a quarter of the time while there is work: xemu, for one, does
		not go on with the drive while he is busy) */
		if (mine.screen == LOOKING || mine.screen == WORKING)
			Sleep((painted_at - start) * 3);
		XVideoWaitForVBlank();
	}
	return 0;
}

/* tells the painter how things are now */
static void give(void)
{
	SDL_LockMutex(lock);
	shared = now;
	snprintf(shared_what, sizeof(shared_what), "%s", now.what);
	given++;
	SDL_UnlockMutex(lock);
}

/* and waits until he shows that: then he is not looking at the games any more */
static void give_and_wait(void)
{
	int i;

	give();
	for (i = 0; i < 1000 && painted - given < 0; i++)
		Sleep(1);
}

/* a black screen and no sound, for whoever is next */
static void leave(void)
{
	/* (the network card would go on writing to memory) */
	linking_shut_down();
	quit = 1;
	SDL_WaitThread(painter, NULL);
	sound_stop();
	pads_stop();
	memset(canvas, 0, sizeof(canvas));
	show();
	show();
}

/* ---------- while it is busy */

static int draw_progress(int percent, const char *what)
{
	int i;

	now.percent = percent;
	now.what = what;
	tune_shape(now.unpacking ? screen_shape(percent) : -1);
	wants_to_stop();
	give();
	/* (no time left for him at all: 4 pictures a second is the least) */
	if (GetTickCount() - painted_at > 250)
		for (i = 0; i < 60 && GetTickCount() - painted_at > 250; i++)
			Sleep(1);
	return stopped;
}

static void busy(int unpacking)
{
	now.screen = WORKING;
	now.unpacking = now.can_stop = unpacking;
	now.percent = 0;
	now.outcome = NOTHING;
	now.what = "";
	stopped = held = 0;
	give_and_wait();
}

static void went(int how, const char *title, const char *words)
{
	now.screen = GAME;
	now.unpacking = now.can_stop = 0;
	now.outcome = how;
	now.grip = 1;
	now.what = "";
	snprintf(now.title, sizeof(now.title), "%s", title);
	snprintf(now.notice, sizeof(now.notice), "%s", words);
	tune_shape(-1);
}

/* asking takes a moment: only when it can be another number */
static void count_room(int again)
{
	static char last;
	const char *folder = installs[now.screen == GAME ? now.chosen : now.row].folder;
	uint64_t room;

	if (!now.found || (!again && folder[0] == last))
		return;
	last = folder[0];
	room = drive_room(folder) / (1024 * 1024) * 10 / 1024;
	snprintf(now.room, sizeof(now.room), "%c: %d.%d GB free", last, (int)(room / 10), (int)(room % 10));
}

static void list_actions(void)
{
	const recomp_install *install = &installs[now.chosen];
	int state = install->state, inside = install->image[0] != 0, startable;
	char path[PATH_SIZE];

	/* (beside an image that is the small xbe that starts it, if there is one) */
	recomp_xbe_path(list, install, 0, path);
	startable = file_exists(path);
	now.action_count = 0;
	if (state == INSTALL_PACKED)
		now.actions[now.action_count++] = UNPACK;
	/* an image starts the one that is in use, and only that */
	if (state == INSTALL_READY && (!inside || (install->on && startable)))
		now.actions[now.action_count++] = PLAY_CUSTOM;
	if (state == INSTALL_RETAIL || state == INSTALL_OLD)
		now.actions[now.action_count++] = SET_UP;
	if (startable && (!inside || !install->away))
		now.actions[now.action_count++] = PLAY_RETAIL;
	if (state == INSTALL_READY)
		now.actions[now.action_count++] = SWITCH;
	if (state == INSTALL_READY || state == INSTALL_OLD)
		now.actions[now.action_count++] = REMOVE;
	now.row = 0;
}

/* ---------- doing */

/* what the store said is out. again: the list is a new one */
static void compare_versions(int again)
{
	static char answer[1000];
	int i;

	if (!linking_newest(answer, sizeof(answer)) && !again)
		return;
	newest_find(answer, "Proteus", VERSION, now.newest);
	for (i = 0; i < now.recomps; i++)
		newest_find(answer, list[i].play, list[i].version, list[i].newest);
}

/* 0 what it found the last time, if that is any good; 1 look; 2 look inside
every image too */
static void look(int how)
{
	char root[4] = "E:";
	ULARGE_INTEGER all;
	int i;

	now.screen = LOOKING;
	now.outcome = NOTHING;
	now.unpacking = now.can_stop = now.found = 0;
	now.what = "";
	stopped = 0;
	give_and_wait();
	now.recomps = recomps_load(list, RECOMPS, "D:\\recomps", &now.bad);
	patches_with(list, now.recomps, "D:\\patches");
	compare_versions(1);
	i = how ? 0 : recomps_recall(list, now.recomps, installs, INSTALLS, FOUND_FILE, draw_progress);
	now.found = i > 0 ? i : 0;
	if (!now.found)
	{
		now.can_stop = 1;
		now.looked[0] = 0;
		recomps_seen = 0;
		for (i = 0; i < DRIVES && now.recomps && !stopped; i++)
		{
			root[0] = drives[i].letter;
			if (GetDiskFreeSpaceExA(root, NULL, &all, NULL) && all.QuadPart)
				snprintf(now.looked + strlen(now.looked), sizeof(now.looked) - strlen(now.looked), "%s%c", i ? " " : "", drives[i].letter);
			now.found = recomps_find(list, now.recomps, root, how == 2, installs, now.found, INSTALLS, draw_progress);
		}
		now.can_stop = 0;
		now.seen = recomps_seen;
		now.halfway = stopped;
	}
	now.found = recomps_tidy(installs, now.found);
	if (!stopped)
		recomps_remember(list, now.recomps, installs, now.found, FOUND_FILE);
	stopped = 0;
	now.what = "";
	now.screen = GAMES;
	now.row = 0;
	count_room(1);
}

static void open_game(int which)
{
	now.chosen = which;
	now.screen = GAME;
	now.outcome = NOTHING;
	list_actions();
}

/* the note is for once: whatever happens, the next start is a normal one */
static void read_note(void)
{
	PLAUNCH_DATA_PAGE page = LaunchDataPage;

	if (!page || page->Header.dwLaunchDataType != LDT_TITLE || memcmp(page->LaunchData, NOTE_MAGIC, 8))
		return;
	memcpy(&note, page->LaunchData, sizeof(note));
	memset(page->LaunchData, 0, sizeof(note));
	note.path[sizeof(note.path) - 1] = note.play[sizeof(note.play) - 1] = 0;
}

/* only when it is on the hard drive, and only when it is not there already */
static void say_where(void)
{
	char mine[PATH_SIZE + 2], old[PATH_SIZE + 2];
	uint32_t length;
	file out = 0;

	snprintf(mine, sizeof(mine), "%.*s\n", (int)XeImageFileName->Length, XeImageFileName->Buffer);
	length = strlen(mine);
	if (strncmp(mine, "\\Device\\Harddisk0\\", 18) || mine[length - 1] != '\n')
		return;
	if (file_exists(WHERE_FILE) && (out = file_open(WHERE_FILE)))
	{
		int same = file_size(out) == length && file_read(out, old, length) && !memcmp(old, mine, length);

		file_close(out);
		if (same)
			return;
	}
	if (folder_make(WHERE_FOLDER) && (out = file_create(WHERE_FILE)))
	{
		file_write(out, mine, length);
		file_close(out);
	}
}

/* The console restarts into it, with the game's folder (or its image) as D:, the
same as from any dashboard: so both versions find the game's files by themselves */
static void start_xbe(const char *path)
{
	char device[PATH_SIZE + 40];
	int i;

	for (i = 0; i < DRIVES - 1 && drives[i].letter != path[0]; i++)
		;
	snprintf(device, sizeof(device), "\\Device\\Harddisk0\\Partition%d%s", drives[i].partition, path + 2);
	leave();
	XLaunchXBE(device);
	XReboot();
}

static void start(int custom)
{
	char path[PATH_SIZE];

	recomp_xbe_path(list, &installs[now.chosen], custom, path);
	start_xbe(path);
}

/* a new one is the game's default.xbe from now on: any dashboard starts it. An
update leaves that as the player had it */
static void set_up(const char *title, const char *words)
{
	recomp_install *install = &installs[now.chosen];
	int is_new = install->state == INSTALL_RETAIL, error = recomp_build(list, install, draw_progress);

	recomp_check(list, install, draw_progress);
	if (!error && is_new && !install->on)
	{
		error = recomp_use(list, install, 1, draw_progress);
		recomp_check(list, install, draw_progress);
	}
	if (error)
		went(WENT_WRONG, "he got away", recomp_error(error));
	else
		went(WENT_WELL, title, words);
}

/* games that have an older one in, from an older recomps folder. Their patches stay in. how many */
static int build_new_ones(void)
{
	char words[80];
	int i, count = 0;

	for (i = 0; i < now.found; i++)
		if (installs[i].state == INSTALL_OLD)
		{
			now.chosen = i;
			busy(0);
			snprintf(words, sizeof(words), "%s %s is in", list[installs[i].recomp].play, list[installs[i].recomp].version);
			set_up("new version", words);
			list_actions();
			count_room(1);
			count++;
		}
	return count;
}

static void take_updates(int what)
{
	char self[PATH_SIZE];

	if (what == UPDATED_ITSELF)
	{
		snprintf(now.getting, sizeof(now.getting), "a new proteus");
		busy(0);
		now.resting = -1;
		draw_progress(50, "he changes, one moment");
		if (update_take_self("D:"))
		{
			draw_progress(100, "here he comes");
			snprintf(self, sizeof(self), "%.*s", (int)XeImageFileName->Length, XeImageFileName->Buffer);
			leave();
			/* (the new one goes on with the note) */
			if (note.magic[0])
			{
				static char data[3072];

				memcpy(data, &note, sizeof(note));
				XLaunchXBEEx(self, data);
			}
			XLaunchXBE(self);
			XReboot();
		}
		now.getting[0] = 0;
		now.resting = patches_resting(STOCK_FILE);
		look(0);
		return;
	}
	if (!update_take("D:\\recomps"))
		return;
	look(0);
	build_new_ones();
}

/* a question first. It can come up right under somebody's thumb: the buttons count a moment later */
static DWORD news_since;

static int is_in(const recomp_install *install) { return install->state == INSTALL_READY || install->state == INSTALL_OLD; }

static void ask_news(int what)
{
	char version[RECOMP_VERSION];
	int i;

	now.news_count = 0;
	if (what == NEWS_ITSELF)
	{
		update_waiting_self("D:", version, sizeof(version));
		snprintf(now.news_name[now.news_count++], UPDATE_NAME, "proteus %s", version);
	}
	else if (what == NEWS_GAMES)
	{
		for (i = 0; i < now.found; i++)
		{
			char game[PATH_SIZE], name[UPDATE_NAME], *end;
			int j;

			/* (one line for two copies of a game. One that is not set up has nothing that can change) */
			for (j = 0; j < i && (installs[j].recomp != installs[i].recomp || !is_in(&installs[j])); j++)
				;
			snprintf(game, sizeof(game), "%s", list[installs[i].recomp].patch[0].path);
			if (j < i || !is_in(&installs[i]) || !(end = strrchr(game, '\\')))
				continue;
			*end = 0;
			if (update_waiting(game, name) && now.news_count++ < NEWS_NAMES)
				strcpy(now.news_name[now.news_count - 1], name);
		}
		/* (only for games that are not here: nobody has to hear about that) */
		if (!now.news_count && update_take("D:\\recomps"))
			look(0);
	}
	else
		for (i = 0; i < now.found; i++)
			if (installs[i].state == INSTALL_OLD)
			{
				if (now.news_count < NEWS_NAMES)
					snprintf(now.news_name[now.news_count], UPDATE_NAME, "%s %s", list[installs[i].recomp].play, list[installs[i].recomp].version);
				now.news_count++;
			}
	if (!now.news_count)
		return;
	now.news = what;
	now.outcome = NOTHING;
	now.screen = NEWS;
	news_since = GetTickCount();
}

static void press_news(int button)
{
	if (GetTickCount() - news_since < 700 || (button != SDL_CONTROLLER_BUTTON_A && button != SDL_CONTROLLER_BUTTON_B))
		return;
	now.screen = GAMES;
	if (button == SDL_CONTROLLER_BUTTON_B)
		now.later |= now.news == NEWS_ITSELF;
	else if (now.news == NEWS_BUILD)
		build_new_ones();
	else
		take_updates(now.news == NEWS_ITSELF ? UPDATED_ITSELF : UPDATED_GAMES);
}

/* a game asked for this: 1 while there is something to wait for. It starts again when all is done, new or not;
when something went wrong he stays there with it */
static int follow_note(int asked, DWORD started, int went_wrong)
{
	int i, played = -1;

	if (!note.magic[0] || (!went_wrong && (asked ? linking_asking() : GetTickCount() - started < NOTE_PATIENCE)))
		return note.magic[0] != 0;
	note.magic[0] = 0;
	now.getting[0] = 0;
	if (went_wrong)
		return 0;
	if (!strncmp(note.path, "\\Device\\Harddisk0\\", 18))
	{
		leave();
		XLaunchXBE(note.path);
		XReboot();
	}
	/* (it ran out of an image: the one that is in the games list then) */
	for (i = 0; i < now.found; i++)
		if (!strcmp(list[installs[i].recomp].play, note.play))
			played = played < 0 ? i : -2;
	if (played >= 0)
	{
		now.chosen = played;
		start(1);
	}
	now.screen = GAMES;
	return 0;
}

static void show_note(void)
{
	now.screen = WORKING;
	now.unpacking = 0;
	now.can_stop = 1;
	now.percent = -1;
	now.what = "he looks for the new one";
	snprintf(now.getting, sizeof(now.getting), "%s", note.play);
}

/* to the drive it is on, or else the first that has room */
static void unpack(void)
{
	recomp_install *install = &installs[now.chosen];
	uint64_t room;
	char where[PATH_SIZE], line[64], *end;
	int i, error;

	busy(1);
	room = recomp_room(install);
	if (!room)
	{
		went(WENT_WRONG, "he got away", recomp_error(RECOMP_BAD_IMAGE));
		return;
	}
	/* (a little more, for the custom version and saves) */
	room += 64 * 1024 * 1024;
	snprintf(where, sizeof(where), "%s", install->folder);
	if ((end = strrchr(where, '\\')))
		*end = 0;
	if (drive_room(where) < room)
	{
		for (i = 0; i < DRIVES; i++)
		{
			snprintf(where, sizeof(where), "%c:\\Games", drives[i].letter);
			if (drive_room(where) >= room)
				break;
		}
		if (i == DRIVES)
		{
			snprintf(line, sizeof(line), "it needs %d MB free on one drive", (int)(room >> 20));
			went(WENT_WRONG, "no room", line);
			return;
		}
	}
	error = recomp_unpack(list, install, where, draw_progress);
	if (error)
	{
		went(WENT_WRONG, error == RECOMP_STOPPED ? "you let go" : "he got away", recomp_error(error));
		return;
	}
	recomps_remember(list, now.recomps, installs, now.found, FOUND_FILE);
	busy(0);
	set_up("unpacked, ready", "starts from the dashboard too now");
}

static void switch_xbe(void)
{
	recomp_install *install = &installs[now.chosen];
	char line[80];
	int custom = !install->on, error;

	busy(0);
	error = recomp_use(list, install, custom, draw_progress);
	recomp_check(list, install, draw_progress);
	snprintf(line, sizeof(line), "%s starts from the dashboard now",
		custom ? list[install->recomp].play : "the original");
	went(error ? WENT_WRONG : WENT_WELL, error ? "he got away" : "switched", error ? recomp_error(error) : line);
}

static void choose(int action)
{
	recomp_install *install = &installs[now.chosen];
	int gone, was;

	switch (action)
	{
	case PLAY_CUSTOM: start(1); break;
	case PLAY_RETAIL: start(0); break;
	case UNPACK: unpack(); break;
	case SET_UP:
		busy(0);
		set_up("all set up", "starts from the dashboard too now");
		break;
	case SWITCH: switch_xbe(); break;
	case REMOVE:
		busy(0);
		was = install->both;
		gone = recomp_remove(list, install);
		recomp_check(list, install, draw_progress);
		went(gone ? WENT_WELL : WENT_WRONG, gone ? "removed" : "he got away",
			gone ? was ? "the patches are still in" : "your game is as it was" : "could not remove it");
		break;
	}
	list_actions();
	count_room(1);
}

/* ---------- patches from other people */

static void look_for_patches(int again)
{
	char root[4] = "E:";
	int i, found;

	now.screen = LOOKING;
	now.found = now.patch_games = 0;
	now.percent = -1;
	now.what = "";
	stopped = 0;
	give_and_wait();
	if (!now.patches || again)
	{
		patches_load("D:\\patches", draw_progress);
		now.patches = patches_load_more("D:\\trainers", draw_progress);
	}
	found = again ? -1 : patches_recall(patch_games, PATCH_GAMES, PATCH_GAMES_FILE);
	if (found < 0)
	{
		now.can_stop = 1;
		for (i = found = 0; i < DRIVES && now.patches && !stopped; i++)
		{
			root[0] = drives[i].letter;
			now.found = found = patches_find(root, patch_games, found, PATCH_GAMES, draw_progress);
		}
		now.can_stop = 0;
		patches_sort(patch_games, found);
		if (!stopped)
			patches_remember(patch_games, found, PATCH_GAMES_FILE);
	}
	stopped = 0;
	now.what = "";
	now.patch_games = found;
	now.screen = PATCH_LIST;
	now.row = 0;
}

/* Jay's whole collection. It replaces the one that was got before, and only when all of it is there */
static void get_collection(void)
{
	static const char *const got_it = "D:\\patches\\new.tmp";
	char words[sizeof(now.notice)];
	int percent, count = 0, again = 2;

	now.sheet = 0;
	snprintf(now.getting, sizeof(now.getting), "jays patches");
	busy(0);
	now.can_stop = 1;
	folder_make("D:\\patches");
	/* (github makes the zip when somebody asks for it, and the first one to ask
	may not get all of it) */
once_more:
	percent = linking_fetch(PATCHES_JAY, got_it);
	snprintf(words, sizeof(words), "%s", percent < 0 ? "no network: the cable is not in" : "the network is busy, try again in a bit");
	if (percent > 0)
	{
		while (linking_fetching(&percent, words, sizeof(words)))
		{
			if (draw_progress(percent, "from github"))
				linking_stop();
			Sleep(30);
		}
		if (words[0] ? !strncmp(words, "it broke off", 12) : !(count = patches_count(got_it)))
		{
			if (again--)
			{
				Sleep(1000);
				goto once_more;
			}
		}
		if (!words[0] && !count)
			snprintf(words, sizeof(words), "it cant use that file, get it on a pc");
		else if (!words[0] && !file_move(got_it, "D:\\patches\\" PATCHES_JAY_FILE))
			snprintf(words, sizeof(words), "could not write it. is the drive full?");
	}
	file_delete(got_it);
	now.can_stop = 0;
	now.getting[0] = 0;
	if (!words[0])
	{
		now.patches = 0;
		look_for_patches(1);
		snprintf(words, sizeof(words), "%d patches by jay n friends are in", count);
		now.outcome = WENT_WELL;
	}
	else
	{
		now.screen = PATCH_LIST;
		now.row = 0;
		now.outcome = WENT_WRONG;
	}
	now.what = "";
	snprintf(now.notice, sizeof(now.notice), "%s", words);
}

static void open_patches(void)
{
	int error;

	now.chosen = now.row;
	now.sheet = 0;
	snprintf(sheet.custom.name, sizeof(sheet.custom.name), "%s", patch_games[now.chosen].name);
	now.sheet = &sheet;
	busy(0);
	error = patches_open(&patch_games[now.chosen], &sheet, draw_progress);
	now.screen = PATCHES;
	now.row = 0;
	now.what = "";
	if (error)
	{
		now.outcome = WENT_WRONG;
		snprintf(now.notice, sizeof(now.notice), "%s", recomp_error(error));
		sheet.rows = 0;
	}
}

static int apply_patches(void)
{
	char why[sizeof(now.notice)];
	int error, i, row = now.row, any = 0, patched;

	busy(0);
	error = patches_apply(&sheet, why, sizeof(why), draw_progress);
	for (i = patched = 0; i < sheet.rows; i++)
	{
		any |= sheet.row[i].parent < 0 && sheet.row[i].on;
		patched |= sheet.row[i].parent < 0 && sheet.row[i].on && !sheet.row[i].base;
	}
	if (!error)
		patch_games[now.chosen].on = patched;
	/* the same game can be in the other list, with something else in use */
	for (i = 0; i < kept_found; i++)
		if (!strcmp(installs[i].folder, sheet.install.folder))
			recomp_check(list, &installs[i], draw_progress);
	now.screen = PATCHES;
	now.row = row;
	now.what = "";
	now.outcome = error ? WENT_WRONG : WENT_WELL;
	snprintf(now.notice, sizeof(now.notice), "%s", why[0] ? why : error ? recomp_error(error)
		: any ? "its in, ur dashboard starts it like that now" : "all out, ur game is as it was");
	return !error;
}

/* ---------- everything out for a while, like for xcat, and in again */

static void after_stock(int good, const char *title, const char *words)
{
	int i;

	now.sheet = 0;
	for (i = 0; i < now.found; i++)
		recomp_check(list, &installs[i], draw_progress);
	/* (the note is what says that patches are in) */
	now.patches = 0;
	now.getting[0] = 0;
	now.resting = patches_resting(STOCK_FILE);
	went(good ? WENT_WELL : WENT_WRONG, title, words);
	now.screen = STOCK;
}

/* what recomp_check knows is in installs, the patched ones come from the other list */
static void take_all(void)
{
	static patch_game one;
	const recomp_install *install;
	char words[sizeof(now.notice)];
	int i, j, error, bad = 0, before = patches_resting(STOCK_FILE), found = now.found;
	file try = file_create("D:\\resting.tmp");

	/* (from a disc there is no place for the list) */
	if (!try || !file_close(try))
	{
		went(WENT_WRONG, "he got away", "proteus has to be on the hard drive for this");
		now.screen = STOCK;
		return;
	}
	file_delete("D:\\resting.tmp");
	kept_found = found;
	look_for_patches(0);
	now.found = found;
	snprintf(now.getting, sizeof(now.getting), "back to stock");
	busy(0);
	now.resting = -1;
	for (i = 0; i < now.patch_games; i++)
		if (patch_games[i].on)
			bad += patches_rest(&patch_games[i], &sheet, STOCK_FILE, draw_progress) != RECOMP_OK;
	for (i = 0; i < found; i++)
	{
		install = &installs[i];
		if (install->patch < 0)
			continue;
		for (j = 0; j < now.patch_games && !(patch_games[j].on && !strcmp(patch_games[j].folder, install->folder)
			&& !strcmp(patch_games[j].image, install->image)); j++)
			;
		if (j < now.patch_games)
			continue;
		memset(&one, 0, sizeof(one));
		one.title = list[install->recomp].patch[install->patch].title;
		snprintf(one.name, sizeof(one.name), "%s", list[install->recomp].name);
		strcpy(one.folder, install->folder);
		strcpy(one.image, install->image);
		error = patches_rest(&one, &sheet, STOCK_FILE, draw_progress);
		bad += error != RECOMP_OK;
	}
	for (i = 0; i < now.patch_games; i++)
		patch_games[i].on = 0;
	i = patches_resting(STOCK_FILE);
	if (bad)
		snprintf(words, sizeof(words), "%d of em did not work, do it again before u run xcat", bad);
	else if (!i)
		snprintf(words, sizeof(words), "theres nothing in any of em, ur good");
	else
		snprintf(words, sizeof(words), "%d game%s stock, byte for byte. A puts em back", i, i == 1 ? " is" : "s are");
	after_stock(!bad, bad ? "not all of em" : before == i && !i ? "stock already" : "all stock", words);
}

static void put_all_back(void)
{
	char words[sizeof(now.notice)];
	int done, left;

	if (!now.patches)
	{
		kept_found = now.found;
		look_for_patches(0);
		now.found = kept_found;
	}
	snprintf(now.getting, sizeof(now.getting), "all back in");
	busy(0);
	now.resting = -1;
	done = patches_awake(&sheet, STOCK_FILE, &left, draw_progress);
	if (left)
		snprintf(words, sizeof(words), "%d in, %d did not work. is the game n its patch still there?", done, left);
	else
		snprintf(words, sizeof(words), "%d game%s like u had em", done, done == 1 ? " is" : "s are");
	after_stock(!left, left ? "not all of em" : "back in", words);
}

static void press_stock(int button)
{
	int resting = now.resting;

	if (button == SDL_CONTROLLER_BUTTON_A && resting)
		put_all_back();
	else if (button == SDL_CONTROLLER_BUTTON_A || (button == SDL_CONTROLLER_BUTTON_X && now.outcome == WENT_WRONG))
		take_all();
	else if (button == SDL_CONTROLLER_BUTTON_B)
	{
		now.screen = GAMES;
		now.outcome = NOTHING;
		now.row = 0;
		count_room(1);
	}
}

/* a file for the patch on this row */
static void back_to_patches(int how, const char *words)
{
	file_delete(GOT_FILE);
	now.screen = PATCHES;
	now.unpacking = now.can_stop = 0;
	now.getting[0] = 0;
	now.what = "";
	now.outcome = how;
	snprintf(now.notice, sizeof(now.notice), "%s", words);
	now.row = picked;
}

static int which_file;

static void browse(int which)
{
	which_file = which;
	snprintf(now.getting, sizeof(now.getting), "%s", which < 0 ? "all of it" : extras_like(&got, which));
	busy(0);
	draw_progress(-1, "looking where it goes");
	if (!places_start(&browser[0], &sheet.install, extras_like(&got, which)))
	{
		back_to_patches(WENT_WRONG, "could not read the game's folders");
		return;
	}
	now.places = &browser[0];
	now.screen = BROWSE;
	now.what = "";
	now.row = 0;
}

static void get_file(void)
{
	const char *link = sheet.row[now.row].link;
	char words[sizeof(now.notice)], name[GOT_NAME];
	int percent;

	picked = now.row;
	extras_name(name, sizeof(name), link);
	snprintf(now.getting, sizeof(now.getting), "%s", name);
	busy(0);
	now.can_stop = 1;
	percent = linking_fetch(link, GOT_FILE);
	if (percent <= 0)
	{
		back_to_patches(WENT_WRONG, percent ? "no network: the cable is not in" : "the network is busy, try again in a bit");
		return;
	}
	while (linking_fetching(&percent, words, sizeof(words)))
	{
		if (draw_progress(percent, name))
			linking_stop();
		Sleep(30);
	}
	now.can_stop = 0;
	if (words[0])
		back_to_patches(WENT_WRONG, words);
	else if (!extras_open(&got, GOT_FILE, name))
		back_to_patches(WENT_WRONG, "it cant use that file, get it on a pc");
	else if (got.count > 1)
	{
		now.got = &got;
		now.screen = PICK;
		now.row = 0;
	}
	else
		browse(0);
}

static void put_file(void)
{
	const places *at = now.places;
	int error, i, any = 0;

	busy(0);
	error = extras_put(&got, which_file, at, draw_progress);
	for (i = 0; i < sheet.fit; i++)
		any |= sheet.row[i].parent < 0 && sheet.row[i].on;
	if (!error && at->inside)
	{
		sheet.extras = 1;
		sheet.changed = sheet.changed || any;
	}
	back_to_patches(error ? WENT_WRONG : WENT_WELL, error ? recomp_error(error)
		: !at->inside ? "its there. what it replaced has .old behind it"
		: any ? "got it. now X puts it in with the patch" : "got it. turn the patch on n it goes in too");
}

static void press_getting(int button)
{
	int up = now.screen == BROWSE && now.places->path[0], good;
	int rows = now.screen == PICK ? got.count + 1 : now.places->rows + up;
	places *next;

	switch (button)
	{
	case SDL_CONTROLLER_BUTTON_DPAD_UP: if (rows) now.row = (now.row + rows - 1) % rows; break;
	case SDL_CONTROLLER_BUTTON_DPAD_DOWN: if (rows) now.row = (now.row + 1) % rows; break;
	case SDL_CONTROLLER_BUTTON_B: back_to_patches(NOTHING, ""); break;
	case SDL_CONTROLLER_BUTTON_A:
		if (now.screen == PICK)
		{
			browse(now.row - 1);
			break;
		}
		if (!rows)
			break;
		/* (the painter looks at the other one) */
		next = now.places == &browser[0] ? &browser[1] : &browser[0];
		*next = *now.places;
		good = up && !now.row ? places_up(next) : places_open(next, now.row - up);
		if (good)
		{
			now.places = next;
			now.row = 0;
			give_and_wait();
		}
		break;
	case SDL_CONTROLLER_BUTTON_X:
		if (now.screen == BROWSE && (now.places->inside || now.places->path[0]))
			put_file();
		break;
	}
}

static int letter(int row) { return patch_games[row].name[0] | 32; }

/* the first game with another letter, up or down from there, round the ends */
static int next_letter(int way)
{
	int last = now.patch_games - 1, row = now.row, now_at = letter(row);

	while (row >= 0 && row <= last && letter(row) == now_at)
		row += way;
	if (way > 0)
		return row > last ? 0 : row;
	row = row < 0 ? last : row;
	while (row && letter(row - 1) == letter(row))
		row--;
	return row;
}

static void press_patches(int button)
{
	int rows = now.screen == PATCH_LIST ? now.patch_games : sheet.rows;
	char path[PATH_SIZE];

	now.outcome = NOTHING;
	switch (button)
	{
	case SDL_CONTROLLER_BUTTON_DPAD_UP: if (rows) now.row = (now.row + rows - 1) % rows; break;
	case SDL_CONTROLLER_BUTTON_DPAD_DOWN: if (rows) now.row = (now.row + 1) % rows; break;
	/* some have hundreds: to the next letter */
	case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
	case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
		if (now.screen == PATCH_LIST && rows)
			now.row = next_letter(button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT ? 1 : -1);
		break;
	case SDL_CONTROLLER_BUTTON_A:
		if (now.screen == PATCH_LIST && rows)
			open_patches();
		else if (rows)
			patches_turn(&sheet, now.row);
		break;
	case SDL_CONTROLLER_BUTTON_X:
		if (now.screen == PATCH_LIST)
			look_for_patches(1);
		else if (sheet.changed)
			apply_patches();
		break;
	case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
		if (now.screen == PATCH_LIST)
			get_collection();
		else if (now.screen == PATCHES && rows && sheet.row[now.row].link[0])
			get_file();
		break;
	case SDL_CONTROLLER_BUTTON_START:
		if (now.screen == PATCHES && patch_games[now.chosen].update)
		{
			now.outcome = WENT_WRONG;
			strcpy(now.notice, "this is an update, start the game itself n it uses it");
		}
		else if (now.screen == PATCHES && (!sheet.changed || apply_patches()))
		{
			/* (what is in use is always called that) */
			snprintf(path, sizeof(path), "%s\\default.xbe", sheet.install.folder);
			/* (an image without the xbe that starts it) */
			if (file_exists(path))
				start_xbe(path);
			now.outcome = WENT_WRONG;
			snprintf(now.notice, sizeof(now.notice), "nothing here starts it, start it from ur dashboard");
		}
		break;
	case SDL_CONTROLLER_BUTTON_B:
		if (now.screen == PATCHES)
		{
			now.screen = PATCH_LIST;
			now.row = now.chosen;
			break;
		}
		now.sheet = 0;
		now.found = kept_found;
		now.chosen = now.row = 0;
		now.screen = GAMES;
		count_room(1);
		break;
	}
}

/* ---------- the store */

/* he works till its thread is through. 1 if that went well */
static int shop_now(int what, int chosen, const char *name)
{
	now.sheet = 0;
	snprintf(now.getting, sizeof(now.getting), "%s", name);
	busy(0);
	now.can_stop = 1;
	shopping_go(what, chosen, 0);
	while (shopping.busy)
	{
		now.can_stop = shopping.can_stop;
		now.resting = shopping.step && !strncmp(shopping.step, "unpacking", 9) ? -1 : now.resting < 0 ? 0 : now.resting;
		if (draw_progress(shopping.percent, shopping.name[0] ? shopping.name : shopping.step))
			shopping.stop = 1;
		Sleep(30);
	}
	now.resting = patches_resting(STOCK_FILE);
	now.can_stop = now.unpacking = 0;
	now.getting[0] = 0;
	now.what = "";
	now.outcome = shopping.good ? NOTHING : WENT_WRONG;
	linking_get(&now.link);
	/* (why there is no network says more than that a site was not found) */
	snprintf(now.notice, sizeof(now.notice), "%s", !shopping.good && !shopping.stop && now.link.trouble[0] ? now.link.trouble : shopping.words);
	return shopping.good;
}

static void store_drive(void)
{
	int tenths = shopping.drives ? (int)((uint64_t)shopping.on[shopping.drive].megabytes * 10 / 1024) : 0;

	snprintf(now.store_drive, sizeof(now.store_drive), "%c: %d.%d GB free", shopping.drives ? shopping.on[shopping.drive].letter : 'E', tenths / 10, tenths % 10);
}

static void open_store(void)
{
	now.store_kind = -1;
	if (!shopping.all)
		shop_now(SHOPPING_LIST, 0, "the store");
	else
		shop_show(shopping.all, -1, "");
	now.store = shopping.all;
	now.screen = STORE;
	now.row = 0;
}

static void open_app(void)
{
	int row = now.row, chosen = shopping.all->shown[row];

	now.store_app = chosen;
	now.store_skip = 0;
	if (!shop_now(SHOPPING_OPEN, chosen, shopping.all->list[chosen].name))
	{
		now.screen = STORE;
		now.row = row;
		return;
	}
	now.store_one = &shopping.one;
	snprintf(now.store_folder, sizeof(now.store_folder), "%s", shopping.folder);
	store_drive();
	now.chosen = row;
	now.screen = STORE_APP;
}

static void get_app(void)
{
	int good = shop_now(SHOPPING_GET, now.store_app, shopping.all->list[now.store_app].name);

	snprintf(now.store_folder, sizeof(now.store_folder), "%s", shopping.folder);
	now.outcome = good ? WENT_WELL : WENT_WRONG;
	now.screen = STORE_APP;
}

static int store_letter(int row) { return shopping.all->list[shopping.all->shown[row]].name[0] | 32; }

static void press_store(int button)
{
	shop *all = shopping.all;
	int rows = all ? all->shown_count : 0, row = now.row, way = button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT ? 1 : -1, letter_there;
	char path[PATH_SIZE + 16];

	now.outcome = NOTHING;
	if (now.screen == STORE_APP)
	{
		int can_get = !shopping.one.refuse[0], here = now.store_folder[0], old = all->list[now.store_app].here == SHOP_OLD;

		if (button == SDL_CONTROLLER_BUTTON_B)
		{
			/* (something may have been put on here) */
			shop_show(all, now.store_kind, "");
			now.screen = STORE;
			now.row = now.chosen < all->shown_count ? now.chosen : 0;
			now.chosen = 0;
		}
		else if (button == SDL_CONTROLLER_BUTTON_A && here)
		{
			snprintf(path, sizeof(path), "%s\\default.xbe", now.store_folder);
			if (file_exists(path))
				start_xbe(path);
			now.outcome = WENT_WRONG;
			snprintf(now.notice, sizeof(now.notice), "its not there any more");
		}
		else if (can_get && ((button == SDL_CONTROLLER_BUTTON_A && !here) || (button == SDL_CONTROLLER_BUTTON_X && here && old)))
			get_app();
		else if (button == SDL_CONTROLLER_BUTTON_X && !here)
		{
			shopping_pick(1);
			store_drive();
		}
		else if (button == SDL_CONTROLLER_BUTTON_DPAD_DOWN && (now.store_skip + 5) * 30 < (int)strlen(all->list[now.store_app].words))
			now.store_skip += 4;
		else if (button == SDL_CONTROLLER_BUTTON_DPAD_UP)
			now.store_skip = now.store_skip > 4 ? now.store_skip - 4 : 0;
		return;
	}
	switch (button)
	{
	case SDL_CONTROLLER_BUTTON_DPAD_UP: if (rows) now.row = (row + rows - 1) % rows; break;
	case SDL_CONTROLLER_BUTTON_DPAD_DOWN: if (rows) now.row = (row + 1) % rows; break;
	case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
	case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
		if (!rows)
			break;
		for (letter_there = store_letter(row); row >= 0 && row < rows && store_letter(row) == letter_there; row += way)
			;
		row = row < 0 ? rows - 1 : row >= rows ? 0 : row;
		while (way < 0 && row && store_letter(row - 1) == store_letter(row))
			row--;
		now.row = row;
		break;
	case SDL_CONTROLLER_BUTTON_X:
		if (!all)
			break;
		now.store_kind = now.store_kind == -2 ? -1 : now.store_kind + 1 < all->kinds ? now.store_kind + 1 : -2;
		now.row = 0;
		shop_show(all, now.store_kind, "");
		break;
	case SDL_CONTROLLER_BUTTON_A: if (rows) open_app(); break;
	case SDL_CONTROLLER_BUTTON_B:
		now.screen = GAMES;
		now.row = now.chosen = 0;
		count_room(1);
		break;
	}
}

static void press_account(int button)
{
	const harbor_state *link = &now.link.harbor;
	int busy, code;

	linking_get(&now.link);
	busy = link->step == HARBOR_BUSY || link->step == HARBOR_CODE;
	code = link->step == HARBOR_IDLE && link->seen.discord == DISCORD_CODE;
	if (button == SDL_CONTROLLER_BUTTON_A && !busy && !code)
		harbor_link();
	else if (button == SDL_CONTROLLER_BUTTON_X && !busy && !code && link->user[0])
		harbor_discord(link->seen.discord != DISCORD_LINKED || link->seen.shown == SHOWN_ASK ? HERE_START
			: link->seen.shown == SHOWN_YES ? HERE_HIDE : link->seen.shown == SHOWN_NO ? HERE_SHOW : HERE_NOTHING);
	else if (button == SDL_CONTROLLER_BUTTON_B && busy)
		harbor_cancel();
	else if (button == SDL_CONTROLLER_BUTTON_B && code)
		harbor_discord(HERE_STOP);
	else if (button == SDL_CONTROLLER_BUTTON_B)
		now.screen = GAMES;
}

static void press(int button)
{
	const recomp *mine = &list[installs[now.chosen].recomp];
	int rows = now.screen == GAMES ? now.found : now.action_count;

	if (now.screen == ACCOUNT && button != SDL_CONTROLLER_BUTTON_BACK)
	{
		press_account(button);
		return;
	}
	if ((now.screen == STORE || now.screen == STORE_APP) && button != SDL_CONTROLLER_BUTTON_BACK)
	{
		press_store(button);
		return;
	}
	if (now.screen == NEWS && button != SDL_CONTROLLER_BUTTON_BACK)
	{
		press_news(button);
		return;
	}
	if (now.screen == STOCK && button != SDL_CONTROLLER_BUTTON_BACK)
	{
		press_stock(button);
		return;
	}
	if (now.screen == FEATURES && button != SDL_CONTROLLER_BUTTON_BACK)
	{
		if (button == SDL_CONTROLLER_BUTTON_B)
			now.screen = GAME;
		return;
	}
	if ((now.screen == PICK || now.screen == BROWSE) && button != SDL_CONTROLLER_BUTTON_BACK)
	{
		press_getting(button);
		return;
	}
	if ((now.screen == PATCH_LIST || now.screen == PATCHES) && button != SDL_CONTROLLER_BUTTON_BACK)
	{
		press_patches(button);
		return;
	}
	switch (button)
	{
	case SDL_CONTROLLER_BUTTON_DPAD_UP: if (rows) now.row = (now.row + rows - 1) % rows; break;
	case SDL_CONTROLLER_BUTTON_DPAD_DOWN: if (rows) now.row = (now.row + 1) % rows; break;
	case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
		if (now.screen == GAMES)
		{
			open_store();
			return;
		}
		break;
	case SDL_CONTROLLER_BUTTON_BACK: running = 0; break;
	case SDL_CONTROLLER_BUTTON_X:
		if (now.screen == GAMES)
			look(now.found ? 1 : 2);
		else if (now.screen == GAME && (mine->features || mine->nexts))
			now.screen = FEATURES;
		break;
	case SDL_CONTROLLER_BUTTON_START:
		if (now.screen == GAMES)
		{
			now.outcome = NOTHING;
			now.screen = STOCK;
		}
		break;
	/* (SDL's name for the white one) */
	case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: if (now.screen == GAMES) now.screen = ACCOUNT; break;
	/* (and the black one) */
	case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
		if (now.screen == GAMES)
		{
			kept_found = now.found;
			look_for_patches(0);
		}
		break;
	case SDL_CONTROLLER_BUTTON_B:
		if (now.screen == GAME)
		{
			now.screen = GAMES;
			now.outcome = NOTHING;
			now.row = now.chosen;
		}
		break;
	case SDL_CONTROLLER_BUTTON_A:
		if (now.screen == GAME && rows)
			choose(now.actions[now.row]);
		else if (now.screen == GAMES && rows)
			open_game(now.row);
		else if (now.screen == GAMES)
			look(1);
		break;
	}
	count_room(0);
}

#ifdef TEST_GAME
/* one normal game, and one in an image of two parts */
static void put_test_games(void)
{
	static const char *const files[][2] =
	{
		{ "testgame\\default.xbe", "Launcher Test Game\\default.xbe" },
		{ "testgame\\data.txt", "Launcher Test Game\\data.txt" },
		{ "packed\\default.xbe", "Launcher Test Packed\\default.xbe" },
		{ "packed\\packed.1.cci", "Launcher Test Packed\\Launcher Test Packed (USA).1.cci" },
		{ "packed\\packed.2.cci", "Launcher Test Packed\\Launcher Test Packed (USA).2.cci" }
	};
	char from[PATH_SIZE], to[PATH_SIZE];
	int i;

	folder_make("E:\\Games");
	folder_make("E:\\Games\\Launcher Test Game");
	folder_make("E:\\Games\\Launcher Test Packed");
	for (i = 0; i < 5; i++)
	{
		snprintf(from, sizeof(from), "D:\\games\\%s", files[i][0]);
		snprintf(to, sizeof(to), "E:\\Games\\%s", files[i][1]);
		CopyFileA(from, to, FALSE);
	}
}
#endif

/* L and R go through a long list, faster and faster while they are held. It stops at the ends */
static void scroll(void)
{
	static DWORD since, last;
	static int way;
	int rows = now.screen == GAMES ? now.found : now.screen == PATCH_LIST ? now.patch_games : now.screen == PATCHES ? sheet.rows
		: now.screen == STORE ? (shopping.all ? shopping.all->shown_count : 0) : now.screen == PICK ? got.count + 1 : now.screen == BROWSE ? now.places->rows + (now.places->path[0] != 0) : 0;
	int left = pad && SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > TRIGGER;
	int right = pad && SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > TRIGGER;
	DWORD time = GetTickCount();
	int step;

	if (!rows || left == right)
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
	step = time - since < 700 ? 1 : time - since < 1800 ? 3 : 8;
	now.row += way * step;
	now.row = now.row < 0 ? 0 : now.row >= rows ? rows - 1 : now.row;
	now.outcome = NOTHING;
}

static uint32_t memory_pages(void)
{
	MM_STATISTICS memory = { .Length = sizeof(memory) };

	return NT_SUCCESS(MmQueryStatistics(&memory)) ? memory.TotalPhysicalPages : 0;
}

int main(void)
{
	char device[40];
	int i, button, asked, what, wrong = 0;
	DWORD started, tried, news_since = 0;

	screen_start();
	pads_start();
	now.big_memory = memory_pages() > 0x4000;
	now.muted = file_exists(MUTE_FILE);
	now.resting = patches_resting(STOCK_FILE);
	sound_start(now.muted);
	lock = SDL_CreateMutex();
	now.screen = LOOKING;
	now.what = "waking up the drives";
	give();
	painter = SDL_CreateThread(paint, "painter", NULL);
	if (!painter)
		XReboot();
	/* (5 seconds for a partition of 2 TB, the kernel goes over the whole table of it:
	so only now, when there is something to look at) */
	for (i = 0; i < DRIVES; i++)
	{
		snprintf(device, sizeof(device), "\\Device\\Harddisk0\\Partition%d\\", drives[i].partition);
		if (!nxIsDriveMounted(drives[i].letter))
			nxMountDrive(drives[i].letter, device);
	}
#ifdef TEST_GAME
	put_test_games();
#endif
	read_note();
	say_where();
	linking_open(VERSION);
	remote_start(0);
	look(0);
	/* (a game that sent somebody here was asked already) */
	if (note.magic[0])
	{
		build_new_ones();
		show_note();
	}
	else
		ask_news(NEWS_BUILD);
	asked = linking_ask_newest(VERSION);
	started = tried = GetTickCount();
	while (running)
	{
#ifdef DEV
		static int rounds;
		snprintf(remote_state, sizeof(remote_state), "rounds %d screen %d found %d row %d note %d pad %d joysticks %d first %s error %s painted %d of %d", ++rounds, now.screen, now.found, now.row, note.magic[0] != 0,
			pad != NULL, SDL_NumJoysticks(), SDL_NumJoysticks() ? (SDL_IsGameController(0) ? "controller" : "no controller") : "none", SDL_GetError(), painted, given);
#endif
		while (running && (button = next_button()) >= 0)
		{
			harbor_touch();
			if (!note.magic[0])
				press(button);
			else if (button == SDL_CONTROLLER_BUTTON_B)
			{
				note.magic[0] = now.getting[0] = 0;
				now.screen = GAMES;
			}
		}
		scroll();
		linking_get(&now.link);
		if (now.news_line[0] && GetTickCount() - news_since > 12000)
			now.news_line[0] = 0;
		if (!now.news_line[0] && harbor_news(now.news_line, sizeof(now.news_line)))
			news_since = GetTickCount();
		/* (it only knows the folder. He has more in there than somebody has games: those get one name) */
		if (now.link.getting[0] && strncmp(now.link.getting, "proteus ", 8))
		{
			char in[80];

			snprintf(in, sizeof(in), "\\recomps\\%s\\", now.link.getting);
			strcpy(now.link.getting, "the other recomps");
			for (i = 0; i < now.found; i++)
			{
				const recomp *its = &list[installs[i].recomp];

				if (strstr(its->patch[0].path, in))
					snprintf(now.link.getting, sizeof(now.link.getting), "%s%.40s%s%s", its->newest[0] ? "" : "a new ", its->play, its->newest[0] ? " " : "", its->newest);
			}
		}
		compare_versions(0);
		/* (what the store says is out is what it goes and gets, that starts some seconds later) */
		if (!now.link.getting[0] && linking_asking())
		{
			now.link.got = -1;
			if (now.newest[0])
				snprintf(now.link.getting, sizeof(now.link.getting), "proteus %s", now.newest);
			for (i = 0; !now.link.getting[0] && i < now.found; i++)
				if (is_in(&installs[i]) && list[installs[i].recomp].newest[0])
					snprintf(now.link.getting, sizeof(now.link.getting), "%.40s %s", list[installs[i].recomp].play, list[installs[i].recomp].newest);
		}
		/* (the cable takes some seconds after the start, a router can take minutes) */
		if (GetTickCount() - tried > (asked ? 30000 : 1000) && (!asked || (now.link.trouble[0] && now.screen == GAMES && !note.magic[0])))
		{
			if (linking_ask_newest(VERSION))
				asked = 1;
			else if (!asked && GetTickCount() - started > 6000)
				linking_no_cable();
			tried = GetTickCount();
		}
		if ((now.screen == GAMES || note.magic[0]) && !linking_asking() && (what = linking_updates()))
		{
			now.getting[0] = 0;
			if (note.magic[0])
			{
				take_updates(what);
				wrong = now.outcome == WENT_WRONG;
			}
			else
				ask_news(what == UPDATED_ITSELF ? NEWS_ITSELF : NEWS_GAMES);
		}
		if (follow_note(asked, started, wrong) && now.screen != WORKING)
			show_note();
		give();
		Sleep(10);
	}
	leave();
	XReboot();
	return 0;
}

/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

MAIN.C: the launcher on the Xbox (nxdk): finds the games that have a recomp,
builds the custom version next to the player's own, starts either one.

Built with TEST_GAME (build.sh test) it first puts the made-up games from
test/testgame on E:, so all of it can be tried without a real game. */

#include "font8x8_basic.h"
#include "linking.h"
#include "recomp.h"

#include <SDL.h>
#include <hal/video.h>
#include <hal/xbox.h>
#include <nxdk/mount.h>
#include <pbkit/pbkit.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#define VERSION "0.3"

enum
{
	LEFT = 48, RIGHT = 592,
	BACKGROUND = 0x050B18, PANEL = 0x0C1E40, LINE = 0x2A62C8, SELECTED = 0x2052B0,
	TITLE = 0x3D8CFF, TEXT = 0xE6EDFC, DIM = 0x8FA6C7, WARN = 0xF08A4A, GOOD = 0x5FD068,
	SMALL = 1, BIG = 2,
	ROWS = 7
};

enum { GAMES, GAME, ACCOUNT };
enum { UNPACK, SET_UP, PLAY_CUSTOM, PLAY_RETAIL, REMOVE, ACTIONS };

/* what it found the last time (cannot be written on a disc: then it looks every time) */
#define FOUND_FILE "D:\\found.txt"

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
static int recomps, bad, found, stopped, can_stop, screen = GAMES, chosen, row, running = 1;
static int actions[ACTIONS], action_count, notice_color;
static char notice[80];
static SDL_GameController *pad;

/* ---------- drawing: filled rectangles, text included */

static void begin_frame(void)
{
	pb_wait_for_vbl();
	pb_target_back_buffer();
	pb_reset();
	pb_fill(0, 0, 640, 480, BACKGROUND);
}

static void end_frame(void)
{
	while (pb_busy())
		;
	while (pb_finished())
		;
}

static int text(int x, int y, int color, int size, const char *string)
{
	int wide = size == BIG ? 2 : 1, tall = size == BIG ? 3 : 2, line, bit, from;

	for (; *string && x + 8 * wide <= 632; string++, x += 9 * wide)
	{
		const char *glyph = font8x8_basic[*string & 127];

		for (line = 0; line < 8; line++)
		{
			for (bit = 0; bit < 8; bit++)
			{
				if (!(glyph[line] >> bit & 1))
					continue;
				for (from = bit; bit < 8 && (glyph[line] >> bit & 1); bit++)
					;
				pb_fill(x + from * wide, y + line * tall, (bit - from) * wide, tall, color);
			}
		}
	}
	return x;
}

static void heading(void)
{
	text(LEFT, 36, TITLE, BIG, "PROTEUS");
	text(RIGHT - (int)strlen(VERSION) * 9, 44, DIM, SMALL, VERSION);
	pb_fill(LEFT, 66, RIGHT - LEFT, 2, LINE);
}

static void prompts(const char *string) { text(LEFT, 424, DIM, SMALL, string); }

/* the next button pressed, -1 if none. The only place that takes events: the
controller plugged in while it is busy has to be noticed too */
static int next_button(void)
{
	SDL_Event event;

	while (SDL_PollEvent(&event))
	{
		if (event.type == SDL_CONTROLLERDEVICEADDED && !pad)
			pad = SDL_GameControllerOpen(event.cdevice.which);
		else if (event.type == SDL_CONTROLLERDEVICEREMOVED && pad)
		{
			SDL_GameControllerClose(pad);
			pad = NULL;
		}
		else if (event.type == SDL_CONTROLLERBUTTONDOWN)
			return event.cbutton.button;
	}
	return -1;
}

static int wants_to_stop(void)
{
	int button;

	while (can_stop && (button = next_button()) >= 0)
		if (button == SDL_CONTROLLER_BUTTON_B)
			stopped = 1;
	return stopped;
}

/* percent below 0: no bar, just what it is looking at */
static int draw_progress(int percent, const char *what)
{
	static DWORD drawn;
	DWORD now = GetTickCount();
	char line[64];

	/* (asked every time: a quick press is gone by the next drawing) */
	if (now - drawn < 100)
		return wants_to_stop();
	drawn = now;
	begin_frame();
	heading();
	if (percent < 0)
	{
		text(LEFT, 200, TEXT, BIG, "LOOKING FOR YOUR GAMES");
		snprintf(line, sizeof(line), "%.58s", what);
		text(LEFT, 240, DIM, SMALL, line);
	}
	else
	{
		text(LEFT, 200, TEXT, BIG, what);
		pb_fill(LEFT, 240, RIGHT - LEFT, 14, PANEL);
		if (percent)
			pb_fill(LEFT, 240, (RIGHT - LEFT) * percent / 100, 14, SELECTED);
	}
	if (can_stop)
		prompts("hold B  stop");
	end_frame();
	return wants_to_stop();
}

static int draw_unpacking(int percent, const char *what)
{
	static DWORD drawn;
	DWORD now = GetTickCount();
	char line[64];

	if (now - drawn < 200)
		return wants_to_stop();
	drawn = now;
	begin_frame();
	heading();
	snprintf(line, sizeof(line), "UNPACKING  %d%%", percent);
	text(LEFT, 200, TEXT, BIG, line);
	pb_fill(LEFT, 240, RIGHT - LEFT, 14, PANEL);
	if (percent)
		pb_fill(LEFT, 240, (RIGHT - LEFT) * percent / 100, 14, SELECTED);
	snprintf(line, sizeof(line), "%.58s", what);
	text(LEFT, 266, DIM, SMALL, line);
	text(LEFT, 300, DIM, SMALL, "this takes some minutes, but only once");
	prompts("hold B  stop");
	end_frame();
	return wants_to_stop();
}

static const char *state_words(const recomp_install *install, int *color)
{
	*color = GOOD;
	switch (install->state)
	{
	case INSTALL_READY: return "ready";
	case INSTALL_OLD: *color = WARN; return "needs an update";
	case INSTALL_RETAIL: *color = DIM; return "not set up yet";
	case INSTALL_PACKED: *color = DIM; return "packed, it has to be unpacked once";
	default: *color = WARN; return "this version of the game is not supported";
	}
}

static void draw_games(void)
{
	char line[80];
	int i, y, color, first = row >= ROWS ? row - ROWS + 1 : 0;

	begin_frame();
	heading();
	if (!recomps)
	{
		text(LEFT, 110, WARN, BIG, "NO RECOMPS HERE");
		text(LEFT, 150, TEXT, SMALL, "the recomps folder next to the launcher is empty.");
		text(LEFT, 172, TEXT, SMALL, "install the launcher again");
	}
	else if (!found)
	{
		text(LEFT, 100, WARN, BIG, "NO GAMES FOUND");
		text(LEFT, 136, TEXT, SMALL, "you need your own copy on the hard drive: a folder like");
		text(LEFT, 158, TEXT, SMALL, "E:\\Games\\Your Game, or a .cci or .iso. it knows these:");
		for (i = 0; i < recomps && i < 9; i++)
			text(LEFT + 18, 190 + i * 22, DIM, SMALL, list[i].name);
	}
	else for (i = first; i < found && i < first + ROWS; i++)
	{
		y = 84 + (i - first) * 46;
		if (i == row)
			pb_fill(LEFT - 8, y - 4, RIGHT - LEFT + 16, 44, SELECTED);
		snprintf(line, sizeof(line), "%.30s", list[installs[i].recomp].name);
		text(LEFT, y, TEXT, SMALL, line);
		snprintf(line, sizeof(line), "%.24s", list[installs[i].recomp].play);
		text(LEFT + 300, y, i == row ? TEXT : DIM, SMALL, line);
		snprintf(line, sizeof(line), "%.58s", installs[i].folder);
		text(LEFT, y + 19, i == row ? TEXT : DIM, SMALL, line);
		state_words(&installs[i], &color);
		pb_fill(RIGHT - 10, y + 4, 10, 10, color);
	}
	if (bad)
	{
		snprintf(line, sizeof(line), "%d recomp%s could not be read", bad, bad == 1 ? "" : "s");
		text(LEFT, 402, WARN, SMALL, line);
	}
	prompts(found ? "A  open    X  look again    Y  account    BACK  dashboard" :
		"X  look inside images    Y  account    BACK  dashboard");
	end_frame();
}

static void list_actions(void)
{
	int state = installs[chosen].state;

	char path[PATH_SIZE];

	action_count = 0;
	if (state == INSTALL_PACKED)
		actions[action_count++] = UNPACK;
	if (state == INSTALL_READY)
		actions[action_count++] = PLAY_CUSTOM;
	if (state == INSTALL_RETAIL || state == INSTALL_OLD)
		actions[action_count++] = SET_UP;
	/* (beside an image that is the small xbe that starts it, if there is one) */
	recomp_xbe_path(list, &installs[chosen], 0, path);
	if (file_exists(path))
		actions[action_count++] = PLAY_RETAIL;
	if (state == INSTALL_READY || state == INSTALL_OLD)
		actions[action_count++] = REMOVE;
	row = 0;
}

static void draw_game(void)
{
	const recomp_install *install = &installs[chosen];
	const recomp *mine = &list[install->recomp];
	const char *words;
	char line[80];
	int i, color;

	begin_frame();
	heading();
	snprintf(line, sizeof(line), "%.30s", mine->name);
	text(LEFT, 88, TEXT, BIG, line);
	snprintf(line, sizeof(line), "%.58s", install->folder);
	text(LEFT, 120, DIM, SMALL, line);
	words = state_words(install, &color);
	snprintf(line, sizeof(line), "%.40s %s: %s", mine->play, mine->version, words);
	text(LEFT, 142, color, SMALL, install->state == INSTALL_UNKNOWN ? words : line);
	if (install->state == INSTALL_UNKNOWN)
	{
		int length = snprintf(line, sizeof(line), "its code, to ask for it: ");

		for (i = 0; i < 8; i++)
			length += snprintf(line + length, sizeof(line) - length, "%02x", install->hash[i]);
		text(LEFT, 164, DIM, SMALL, line);
	}
	for (i = 0; i < action_count; i++)
	{
		static const char *const names[ACTIONS] = { "UNPACK FOR ", "SET UP ", "PLAY ", "PLAY THE ORIGINAL", "REMOVE " };
		int action = actions[i];

		if (i == row)
			pb_fill(LEFT - 8, 196 + i * 40, RIGHT - LEFT + 16, 34, SELECTED);
		snprintf(line, sizeof(line), "%s%.18s",
			action == SET_UP && install->state == INSTALL_OLD ? "UPDATE " : names[action],
			action == PLAY_RETAIL ? "" : mine->play);
		text(LEFT, 201 + i * 40, TEXT, BIG, line);
	}
	if (notice[0])
		text(LEFT, 336, notice_color, SMALL, notice);
	text(LEFT, 380, DIM, SMALL, install->image[0] ? "your image stays as it is"
		: "your own default.xbe is never changed");
	prompts("A  choose     B  back     BACK  dashboard");
	end_frame();
}

/* linking.c does the work */
static void draw_account(void)
{
	linking_state link;
	char line[80];

	linking_get(&link);
	begin_frame();
	heading();
	text(LEFT, 88, TEXT, BIG, "XBOXHOMEBREW ACCOUNT");
	switch (link.step)
	{
	case LINKING_CODE:
		text(LEFT, 136, TEXT, SMALL, "on your phone or pc go to");
		text(LEFT, 162, TITLE, BIG, "xboxhomebrew.store/account");
		text(LEFT, 206, TEXT, SMALL, "sign in, and type this in:");
		pb_fill(LEFT, 232, 188, 48, PANEL);
		snprintf(line, sizeof(line), "%.3s %s", link.code, link.code + 3);
		text(LEFT + 32, 244, TEXT, BIG, line);
		text(LEFT, 300, DIM, SMALL, "waiting for you. the code is good for ten minutes");
		prompts("B  stop");
		break;
	case LINKING_BUSY:
		text(LEFT, 136, DIM, SMALL, link.words);
		prompts("B  stop");
		break;
	default:
		if (link.user[0])
		{
			snprintf(line, sizeof(line), "this xbox is linked to %.34s", link.user);
			text(LEFT, 136, GOOD, SMALL, line);
			text(LEFT, 162, TEXT, SMALL, "custom maps you send in from a game are under your name.");
			text(LEFT, 184, DIM, SMALL, "unlink it on xboxhomebrew.store/account");
		}
		else
		{
			text(LEFT, 136, TEXT, SMALL, "link this xbox and custom maps you send in from a game");
			text(LEFT, 158, TEXT, SMALL, "are under your name. once, for every game that has it.");
		}
		if (link.step == LINKING_FAILED)
			text(LEFT, 336, WARN, SMALL, link.words);
		prompts(link.user[0] ? "A  link to another account     B  back" : "A  link this xbox     B  back");
	}
	end_frame();
}

/* ---------- doing */

/* 0 what it found the last time, if that is any good; 1 look; 2 look inside
every image too */
static void look(int how)
{
	char root[4] = "E:";
	int i;

	draw_progress(-1, "");
	stopped = 0;
	recomps = recomps_load(list, RECOMPS, "D:\\recomps", &bad);
	found = how ? -1 : recomps_recall(list, recomps, installs, INSTALLS, FOUND_FILE, draw_progress);
	if (found <= 0)
	{
		found = 0;
		can_stop = 1;
		for (i = 0; i < DRIVES && recomps && !stopped; i++)
		{
			root[0] = drives[i].letter;
			found = recomps_find(list, recomps, root, how == 2, installs, found, INSTALLS, draw_progress);
		}
		can_stop = 0;
	}
	found = recomps_tidy(installs, found);
	if (!stopped)
		recomps_remember(list, recomps, installs, found, FOUND_FILE);
	stopped = 0;
	screen = GAMES;
	row = 0;
}

static void open_game(int which)
{
	chosen = which;
	screen = GAME;
	notice[0] = 0;
	list_actions();
}

/* The console restarts into it, with the game's folder as D:, the same as
from any dashboard: so both versions find the game's files by themselves */
static void start(int custom)
{
	char path[PATH_SIZE], device[PATH_SIZE + 40];
	int i;

	recomp_xbe_path(list, &installs[chosen], custom, path);
	for (i = 0; i < DRIVES - 1 && drives[i].letter != path[0]; i++)
		;
	snprintf(device, sizeof(device), "\\Device\\Harddisk0\\Partition%d%s", drives[i].partition, path + 2);
	begin_frame();
	end_frame();
	pb_kill();
	linking_shut_down();
	XLaunchXBE(device);
	XReboot();
}

static void set_up(void)
{
	recomp_install *install = &installs[chosen];
	int error = recomp_build(list, install, draw_progress);

	recomp_check(list, install, draw_progress);
	snprintf(notice, sizeof(notice), "%s", error ? recomp_error(error) : "done. have fun");
	notice_color = error ? WARN : GOOD;
}

/* to the drive it is on, or else the first that has room */
static void unpack(void)
{
	recomp_install *install = &installs[chosen];
	uint64_t room;
	char where[PATH_SIZE], *end;
	int i, error;

	draw_progress(-1, "");
	notice_color = WARN;
	room = recomp_room(install);
	if (!room)
	{
		snprintf(notice, sizeof(notice), "%s", recomp_error(RECOMP_BAD_IMAGE));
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
			snprintf(notice, sizeof(notice), "it needs %d MB free on one drive", (int)(room >> 20));
			return;
		}
	}
	stopped = 0;
	can_stop = 1;
	error = recomp_unpack(list, install, where, draw_unpacking);
	can_stop = stopped = 0;
	if (error)
	{
		snprintf(notice, sizeof(notice), "%s", recomp_error(error));
		return;
	}
	recomps_remember(list, recomps, installs, found, FOUND_FILE);
	set_up();
}

static void choose(int action)
{
	recomp_install *install = &installs[chosen];
	int error;

	notice[0] = 0;
	switch (action)
	{
	case PLAY_CUSTOM: start(1); break;
	case PLAY_RETAIL: start(0); break;
	case UNPACK: unpack(); break;
	case SET_UP: set_up(); break;
	case REMOVE:
		error = !recomp_remove(list, install);
		recomp_check(list, install, draw_progress);
		snprintf(notice, sizeof(notice), "%s", error ? "could not remove it" : "removed. your game is as it was");
		notice_color = error ? WARN : GOOD;
		break;
	}
	list_actions();
}

static void press_account(int button)
{
	linking_state link;
	int busy;

	linking_get(&link);
	busy = link.step == LINKING_BUSY || link.step == LINKING_CODE;
	if (button == SDL_CONTROLLER_BUTTON_A && !busy)
		linking_start();
	else if (button == SDL_CONTROLLER_BUTTON_B && busy)
		linking_stop();
	else if (button == SDL_CONTROLLER_BUTTON_B)
		screen = GAMES;
}

static void press(int button)
{
	int rows = screen == GAMES ? found : action_count;

	if (screen == ACCOUNT && button != SDL_CONTROLLER_BUTTON_BACK)
	{
		press_account(button);
		return;
	}

	switch (button)
	{
	case SDL_CONTROLLER_BUTTON_DPAD_UP: if (rows) row = (row + rows - 1) % rows; break;
	case SDL_CONTROLLER_BUTTON_DPAD_DOWN: if (rows) row = (row + 1) % rows; break;
	case SDL_CONTROLLER_BUTTON_BACK: running = 0; break;
	case SDL_CONTROLLER_BUTTON_X: if (screen == GAMES) look(found ? 1 : 2); break;
	case SDL_CONTROLLER_BUTTON_Y: if (screen == GAMES) screen = ACCOUNT; break;
	case SDL_CONTROLLER_BUTTON_B:
		if (screen == GAME)
		{
			screen = GAMES;
			row = chosen;
		}
		break;
	case SDL_CONTROLLER_BUTTON_A:
		if (screen == GAME)
			choose(actions[row]);
		else if (found)
			open_game(row);
		break;
	}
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

int main(void)
{
	char device[40];
	int i;

	XVideoSetMode(640, 480, 32, REFRESH_DEFAULT);
	SDL_Init(SDL_INIT_GAMECONTROLLER);
	pb_size(2 * 1024 * 1024);
	if (pb_init())
	{
		Sleep(3000);
		XReboot();
	}
	pb_show_front_screen();
	for (i = 0; i < DRIVES; i++)
	{
		snprintf(device, sizeof(device), "\\Device\\Harddisk0\\Partition%d\\", drives[i].partition);
		if (!nxIsDriveMounted(drives[i].letter))
			nxMountDrive(drives[i].letter, device);
	}
#ifdef TEST_GAME
	put_test_games();
#endif
	linking_look();
	look(0);
	if (found == 1)
		open_game(0);

	while (running)
	{
		int button;

		while (running && (button = next_button()) >= 0)
			press(button);
		if (screen == GAMES)
			draw_games();
		else if (screen == ACCOUNT)
			draw_account();
		else
			draw_game();
	}
	pb_kill();
	linking_shut_down();
	XReboot();
	return 0;
}

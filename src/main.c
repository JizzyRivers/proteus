/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

MAIN.C: the launcher on the Xbox (nxdk): finds the games that have a recomp,
builds the custom version next to the player's own, starts either one.

Built with TEST_GAME (build.sh test) it first puts the made-up game from
test/testgame on E:, so all of it can be tried without any real game. */

#include "font8x8_basic.h"
#include "recomp.h"

#include <SDL.h>
#include <hal/video.h>
#include <hal/xbox.h>
#include <nxdk/mount.h>
#include <pbkit/pbkit.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#define VERSION "0.1"

enum
{
	LEFT = 48, RIGHT = 592,
	BACKGROUND = 0x050B18, PANEL = 0x0C1E40, LINE = 0x2A62C8, SELECTED = 0x2052B0,
	TITLE = 0x3D8CFF, TEXT = 0xE6EDFC, DIM = 0x8FA6C7, WARN = 0xF08A4A, GOOD = 0x5FD068,
	SMALL = 1, BIG = 2,
	ROWS = 7
};

enum { GAMES, GAME };
enum { SET_UP, PLAY_CUSTOM, PLAY_RETAIL, REMOVE, ACTIONS };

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
static int recomps, bad, found, screen = GAMES, chosen, row, running = 1;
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
	text(LEFT, 36, TITLE, BIG, "RECOMP LAUNCHER");
	text(RIGHT - (int)strlen(VERSION) * 9, 44, DIM, SMALL, VERSION);
	pb_fill(LEFT, 66, RIGHT - LEFT, 2, LINE);
}

static void prompts(const char *string) { text(LEFT, 424, DIM, SMALL, string); }

/* percent below 0: no bar, just what it is looking at */
static void draw_progress(int percent, const char *what)
{
	static DWORD drawn;
	DWORD now = GetTickCount();
	char line[64];

	if (now - drawn < 100)
		return;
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
	end_frame();
}

static const char *state_words(const recomp_install *install, int *color)
{
	*color = GOOD;
	switch (install->state)
	{
	case INSTALL_READY: return "ready";
	case INSTALL_OLD: *color = WARN; return "needs an update";
	case INSTALL_RETAIL: *color = DIM; return "not set up yet";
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
		text(LEFT, 136, TEXT, SMALL, "you need your own copy, in a folder on the hard drive,");
		text(LEFT, 158, TEXT, SMALL, "like E:\\Games\\Your Game\\default.xbe. it knows these:");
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
	prompts(found ? "A  open     X  look again     BACK  dashboard" : "X  look again     BACK  dashboard");
	end_frame();
}

static void list_actions(void)
{
	int state = installs[chosen].state;

	action_count = 0;
	if (state == INSTALL_READY)
		actions[action_count++] = PLAY_CUSTOM;
	if (state == INSTALL_RETAIL || state == INSTALL_OLD)
		actions[action_count++] = SET_UP;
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
		static const char *const names[ACTIONS] = { "SET UP ", "PLAY ", "PLAY THE ORIGINAL", "REMOVE " };
		int action = actions[i];

		if (i == row)
			pb_fill(LEFT - 8, 196 + i * 40, RIGHT - LEFT + 16, 34, SELECTED);
		snprintf(line, sizeof(line), "%s%.22s",
			action == SET_UP && install->state == INSTALL_OLD ? "UPDATE " : names[action],
			action == PLAY_RETAIL ? "" : mine->play);
		text(LEFT, 201 + i * 40, TEXT, BIG, line);
	}
	if (notice[0])
		text(LEFT, 336, notice_color, SMALL, notice);
	text(LEFT, 380, DIM, SMALL, "your own default.xbe is never changed");
	prompts("A  choose     B  back     BACK  dashboard");
	end_frame();
}

/* ---------- doing */

static void look(void)
{
	char root[4] = "E:";
	int i;

	draw_progress(-1, "");
	found = 0;
	recomps = recomps_load(list, RECOMPS, "D:\\recomps", &bad);
	for (i = 0; i < DRIVES; i++)
	{
		root[0] = drives[i].letter;
		found = recomps_find(list, recomps, root, installs, found, INSTALLS, draw_progress);
	}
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
	XLaunchXBE(device);
	XReboot();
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
	case SET_UP:
		error = recomp_build(list, install, draw_progress);
		recomp_check(list, install, draw_progress);
		snprintf(notice, sizeof(notice), "%s", error ? recomp_error(error) : "done. have fun");
		notice_color = error ? WARN : GOOD;
		break;
	case REMOVE:
		error = !recomp_remove(list, install);
		recomp_check(list, install, draw_progress);
		snprintf(notice, sizeof(notice), "%s", error ? "could not remove it" : "removed. your game is as it was");
		notice_color = error ? WARN : GOOD;
		break;
	}
	list_actions();
}

static void press(int button)
{
	int rows = screen == GAMES ? found : action_count;

	switch (button)
	{
	case SDL_CONTROLLER_BUTTON_DPAD_UP: if (rows) row = (row + rows - 1) % rows; break;
	case SDL_CONTROLLER_BUTTON_DPAD_DOWN: if (rows) row = (row + 1) % rows; break;
	case SDL_CONTROLLER_BUTTON_BACK: running = 0; break;
	case SDL_CONTROLLER_BUTTON_X: if (screen == GAMES) look(); break;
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
static void copy(const char *from, const char *to)
{
	CopyFileA(from, to, FALSE);
}

static void put_test_game(void)
{
	CreateDirectoryA("E:\\Games", NULL);
	CreateDirectoryA("E:\\Games\\Launcher Test Game", NULL);
	copy("D:\\testgame\\default.xbe", "E:\\Games\\Launcher Test Game\\default.xbe");
	copy("D:\\testgame\\data.txt", "E:\\Games\\Launcher Test Game\\data.txt");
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
	put_test_game();
#endif
	look();
	if (found == 1)
		open_game(0);

	while (running)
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
				press(event.cbutton.button);
		}
		if (screen == GAMES)
			draw_games();
		else
			draw_game();
	}
	pb_kill();
	XReboot();
	return 0;
}

/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

PHAROS.C: the list on the left, the picked one on the right. Positions are
pixels of 640x480, for text the line the letters stand on. */

#include "pharos.h"
#include "pottery.h"
#include "proteus.h"

#include <stdio.h>
#include <string.h>

enum { LEFT = 48, LIST = 368, SIDE = 392, RIGHT = 592, ROW_TOP = 120, ROW_HIGH = 25, BOTTOM = 424 };

const char *const pharos_shelves[SHELVES] = { "recent", "favourites", "everything", "games", "emulators", "homebrew", "openbor", "apps" };

static const char keys[] = "abcdefghijklmnopqrstuvwxyz0123456789-' \b";

char pharos_key(int key) { return keys[key]; }

static const pharos_view *v;

/* ---------- the pot it is all painted on */

/* what every shelf has around it */
static const int borders[SHELVES] = { BORDER_WAVES, BORDER_LEAVES, BORDER_RAYS, BORDER_MEANDER, BORDER_TONGUES, BORDER_DOTS, BORDER_TEETH, BORDER_LOTUS };
/* and every kind of thing its pot */
static const int pots[KINDS] = { POT_AMPHORA, POT_CUP, POT_JUG, POT_MIXER, POT_OIL };

enum { CLAY_DARK = 0xB4622F, CLAY_LIGHT = 0xD6844F };

/* the marks of the wheel it was made on, n one wave of light that goes over it */
static void clay(uint32_t now, int left, int top, int right, int bottom)
{
	int y, light = (int)(now % 16000 * (bottom - top + 260) / 16000) - 130 + top;

	for (y = top; y < bottom; y++)
	{
		int far = y > light ? y - light : light - y, turn = (y * 7 + y / 9 * 5) % 23;
		uint32_t color = turn < 2 ? mix(INSET, CLAY_DARK, 0.45f) : turn == 9 ? mix(INSET, CLAY_LIGHT, 0.4f) : INSET;

		if (far < 110)
			color = mix(color, CLAY_LIGHT, (110 - far) / 260.0f);
		rectangle(left, y, right, y + 1, color);
	}
}

static void grounds(uint32_t now)
{
	int x;

	rectangle(0, 0, LIST + 10, BOTTOM, SHEET);
	clay(now, LIST + 10, 0, WIDTH, BOTTOM);
	/* where the glaze ends: a line of clay, and one of glaze again */
	for (x = 0; x < 2; x++)
		rectangle(LIST + 13 + x * 3, 0, LIST + 14 + x * 3, BOTTOM, INK);
	rectangle(0, BOTTOM, WIDTH, HEIGHT, BAND);
	border(borders[v->inside ? SHELF_KIND + KIND_EMULATOR : v->room ? SHELF_KIND + KIND_APP : v->shelf], 0, WIDTH, BOTTOM - 1, 10, 0, mix(BAND, AMBER, 0.8f));
}

/* words on lines of this width, most of them at most. How many lines it took */
static int paragraph(int x, int y, int width, int high, int most, int face, uint32_t color, const char *words)
{
	char line[160];
	int lines = 0;

	while (*words && lines < most)
	{
		int fits = 0, i;

		for (i = 1; i < (int)sizeof(line) - 4; i++)
		{
			if (words[i] && words[i] != ' ')
				continue;
			snprintf(line, sizeof(line), "%.*s", i, words);
			if (text_width(face, line) > width)
				break;
			fits = i;
			if (!words[i])
				break;
		}
		/* one long word, or the last line that has more behind it */
		if (!fits || (lines == most - 1 && words[fits]))
		{
			snprintf(line, sizeof(line), "%s", words);
			text_fit(x, y + lines * high, width, face, 1, color, line);
			return lines + 1;
		}
		snprintf(line, sizeof(line), "%.*s", fits, words);
		text(x, y + lines * high, face, color, line);
		lines++;
		words += fits;
		while (*words == ' ')
			words++;
	}
	return lines;
}

/* ---------- pieces */

typedef struct { const char *key, *words; } button;

static void buttons(const button *list, int count)
{
	int i, x = LEFT;

	for (i = 0; i < count; i++)
	{
		x = (int)text(x, 456, FACE_KEY, AMBER, list[i].key) + 6;
		x = (int)text(x, 456, FACE_TEXT_3, FOAM, list[i].words) + 12;
	}
}

static void header(void)
{
	char line[40];
	int x;

	if (v->inside)
		text_fit(LEFT, 60, LIST - LEFT - 8, FACE_ACTION, 3, FOAM, v->inside);
	else
	{
		wordmark(LEFT - 12, 14);
		text(LEFT + 158, 60, FACE_KEY, AMBER, v->version);
	}
	/* the shelf, with its neighbours */
	x = (int)text(LEFT, 92, FACE_ACTION, AMBER, pharos_shelves[v->shelf]) + 8;
	snprintf(line, sizeof(line), "%d", v->all->shown_count);
	x = (int)text(x, 92, FACE_TEXT, FOAM, line) + 18;
	if (v->search[0] || v->typing)
	{
		snprintf(line, sizeof(line), "\"%s%s\"", v->search, v->typing ? "_" : "");
		text_right(LIST - 8, 92, FACE_TEXT, AMBER, line);
	}
	else
	{
		const char *next = pharos_shelves[(v->shelf + 1) % v->shelves];

		if (x + text_width(FACE_TEXT, next) < LIST - 8)
			text(x, 92, FACE_TEXT, QUIET, next);
	}
	border(borders[v->shelf], LEFT, LIST - 8, 99, 9, 0, AMBER);
}

static void list_rows(void)
{
	const library *all = v->all;
	static int first;
	int i, rows = v->typing ? PHAROS_ROWS - 5 : PHAROS_ROWS, last = all->shown_count - rows;

	first = v->row < first ? v->row : v->row >= first + rows ? v->row - rows + 1 : first;
	first = first > last ? last : first;
	first = first < 0 ? 0 : first;
	for (i = 0; i < rows && first + i < all->shown_count; i++)
	{
		const program *one = &all->list[all->shown[first + i]];
		int y = ROW_TOP + i * ROW_HIGH, picked = first + i == v->row;

		if (picked)
			rectangle(LEFT - 10, y - 2, LIST + 8, y + ROW_HIGH - 2, AMBER);
		if (one->favourite)
			disc(LEFT - 1, y + 11, 3.5f, picked ? HANDS : FOAM);
		text_fit(LEFT + 9, y + 17, LIST - LEFT - 16, FACE_ROW, 4, picked ? INK : FOAM, one->name);
	}
	/* where in the list this is */
	if (all->shown_count > rows)
	{
		int high = rows * ROW_HIGH, bar = high * rows / all->shown_count;

		bar = bar < 12 ? 12 : bar;
		i = ROW_TOP - 2 + (int)((int64_t)(high - bar) * first / last);
		rectangle(LIST + 2, ROW_TOP - 2, LIST + 5, ROW_TOP - 2 + high, mix(SHEET, INSET, 0.6f));
		rectangle(LIST + 2, i, LIST + 5, i + bar, FOAM_SHADE);
	}
}

static uint32_t ease(uint32_t since, uint32_t now, uint32_t time, float *t)
{
	uint32_t passed = now - since;
	float at = passed >= time ? 1 : (float)passed / time;

	*t = at * at * (3 - 2 * at);
	return passed;
}

static void picture(uint32_t now)
{
	const program *one = &v->all->list[v->all->shown[v->row]];
	int x = SIDE + (ART_WIDE - v->art_wide) / 2, y = 40 + (ART_HIGH - v->art_high) / 2, i;
	static const program *last;
	static uint32_t since;
	float grown;

	if (!v->art_wide)
	{
		last = 0;
		pot(v->inside ? POT_CUP : pots[one->kind], SIDE + ART_WIDE / 2, 290, v->inside || one->kind == KIND_EMULATOR ? 88 : one->kind == KIND_OPENBOR ? 170 : 210, INK, INSET);
		return;
	}
	if (last != one)
	{
		last = one;
		since = now;
	}
	ease(since, now, 900, &grown);
	window(x, y, x + v->art_wide, y + v->art_high, grown, INK);
	rectangle(x - 3, y - 3, x + v->art_wide + 3, y + v->art_high + 3, INK);
	for (i = 0; i < v->art_high; i++)
		memcpy(&canvas[y + i][x], v->art + i * v->art_wide, v->art_wide * 4);
}

static void side(uint32_t now)
{
	const program *one = &v->all->list[v->all->shown[v->row]];
	char line[90];
	int y = 352;

	picture(now);
	y += 20 * paragraph(SIDE, y, RIGHT - SIDE, 20, 2, FACE_TEXT, INK, v->it.title[0] ? v->it.title : one->name);
	snprintf(line, sizeof(line), "%s%s%s", v->it.year, v->it.year[0] && v->it.genre[0] ? "  " : "", v->it.genre);
	if (line[0])
	{
		text_fit(SIDE, y, RIGHT - SIDE, FACE_QUIET, 2, 0x5E1A10, line);
		y += 18;
	}
	if (y < 414)
		text_fit(SIDE, y, RIGHT - SIDE, FACE_QUIET, 2, 0x4A2A1A, v->it.maker[0] ? v->it.maker : one->folder);
}

static void letters(void)
{
	int i;

	for (i = 0; i < KEYS_WIDE * KEYS_HIGH; i++)
	{
		char key[8] = { keys[i] };
		int x = LEFT + i % KEYS_WIDE * 32, y = 284 + i / KEYS_WIDE * 31;

		if (keys[i] == ' ')
			strcpy(key, "sp");
		else if (keys[i] == '\b')
			strcpy(key, "del");
		rectangle(x, y, x + 28, y + 27, i == v->key ? AMBER : INSET);
		text(x + 14 - (int)(text_width(FACE_TEXT, key) / 2 + 0.5f), y + 19, FACE_TEXT, i == v->key ? INK : FOAM, key);
	}
}

/* one picture over the whole screen, with what it is under it */
static void gallery(uint32_t now)
{
	const program *one = &v->all->list[v->all->shown[v->row]];
	int x = (WIDTH - v->big_wide) / 2, y = 44 + (BIG_HIGH - v->big_high) / 2, i;
	char line[60];

	static const uint32_t *last;
	static int last_page = -1;
	static uint32_t since;
	float grown;

	clay(now, 0, 0, WIDTH, BOTTOM);
	if (last_page != v->page || last != v->big)
		since = now;
	last_page = v->page, last = v->big_wide ? v->big : 0;
	ease(since, now, 1100, &grown);
	if (v->big_wide)
	{
		window(x, y, x + v->big_wide, y + v->big_high, grown, INK);
		rectangle(x - 3, y - 3, x + v->big_wide + 3, y + v->big_high + 3, INK);
	}
	for (i = 0; i < v->big_high && v->big_wide; i++)
		memcpy(&canvas[y + i][x], v->big + i * v->big_wide, v->big_wide * 4);
	if (v->reading)
		paragraph(LEFT, 60, RIGHT - LEFT, 24, 13, FACE_TEXT, INK, v->it.words);
	if (!v->pages)
		{
		pot(pots[one->kind], WIDTH / 2, 330, one->kind == KIND_EMULATOR ? 160 : 260, INK, INSET);
		text(LEFT, 380, FACE_TITLE, INK, "no pictures of this one");
	}
	text_fit(LEFT, 414, 330, FACE_TEXT, 3, INK, v->it.title[0] ? v->it.title : one->name);
	if (v->pages)
	{
		snprintf(line, sizeof(line), "%s   %d of %d", v->caption, v->page + 1, v->pages);
		text_right(RIGHT, 414, FACE_TEXT, 0x5E1A10, line);
	}
}

static void nothing(void)
{
	const char *title = "nothing here", *words = "try another shelf, left or right";

	if (v->search[0])
		title = "no match", words = "BLACK changes the search, B clears it";
	else if (v->shelf == SHELF_RECENT)
		words = "what u start shows up here. right for the rest";
	else if (v->shelf == SHELF_FAVOURITES)
		words = "X on anything makes it one of these";
	text(LEFT, 170, FACE_TITLE, FOAM, title);
	paragraph(LEFT, 198, LIST - LEFT - 10, 22, 3, FACE_TEXT, QUIET, words);
}

static void looking(uint32_t now)
{
	char line[40];
	int i;

	wordmark(LEFT - 12, 14);
	emblem_pharos(SIDE - 28, 92, 1, now % 12566 * 0.001f);
	/* (its light and its sea go over the edges) */
	rectangle(0, 72, LIST + 10, BOTTOM, SHEET);
	rectangle(0, BOTTOM, WIDTH, HEIGHT, BAND);
	border(BORDER_WAVES, 0, WIDTH, BOTTOM - 1, 10, now * 0.03f, mix(BAND, AMBER, 0.8f));
	border(BORDER_WAVES, LEFT, LIST - 8, 99, 9, now * 0.03f, AMBER);
	text_fit(LEFT, 190, LIST - LEFT - 10, v->inside ? FACE_ACTION : FACE_TITLE, v->inside ? 3 : 1, FOAM, v->inside ? v->inside : "going over the island");
	snprintf(line, sizeof(line), v->inside ? "%d games so far" : "%d found so far", v->found);
	text(LEFT, 220, FACE_ACTION, AMBER, line);
	text_fit(LEFT, 246, LIST - LEFT - 10, FACE_QUIET, 2, QUIET, v->what);
	for (i = 0; i < 8; i++)
		disc(LEFT + 5 + i * 18, 280, i == (int)(now / 150 % 8) ? 5 : 3, i == (int)(now / 150 % 8) ? AMBER : QUIET);
}

static void bar(int x, int y, int wide, unsigned part, unsigned all)
{
	int full = all ? (int)((uint64_t)wide * part / all) : 0;

	rectangle(x, y, x + wide, y + 9, mix(INSET, INK, 0.28f));
	rectangle(x, y, x + full, y + 9, INK);
}

static void size_words(char *words, int size, unsigned mb)
{
	if (mb < 10240)
		snprintf(words, size, "%u MB", mb);
	else
		snprintf(words, size, "%u GB", mb / 1024);
}

/* what he does himself. No things to start here, so the bare clay has how the xbox is */
static void room(void)
{
	static const char *const names[ROOM_ROWS] = { "look for new things", "ftp server", "drive C", "restart the xbox", "turn it off" };
	static const char *const why[ROOM_ROWS] = { "goes over all the drives again", "so a pc can put things on here", "locked: a pc cannot break the system by accident",
		"back to the dash it starts with", "" };
	char line[90], part[24];
	int i, y;

	text(LEFT, 92, FACE_ACTION, AMBER, "back room");
	border(BORDER_LOTUS, LEFT, LIST - 8, 99, 9, 0, AMBER);
	for (i = 0; i < ROOM_ROWS; i++)
	{
		int picked = i == v->room_row;

		y = ROW_TOP + 8 + i * 32;
		if (picked)
			rectangle(LEFT - 10, y - 4, LIST + 8, y + 26, AMBER);
		text(LEFT + 9, y + 17, FACE_ROW, picked ? INK : FOAM, names[i]);
		if (v->room_state[i])
			text_right(LIST - 6, y + 17, FACE_STATE, picked ? INK : AMBER, v->room_state[i]);
	}
	paragraph(LEFT + 9, 346, LIST - LEFT - 16, 20, 2, FACE_TEXT, QUIET, why[v->room_row]);
	/* the clay */
	pot(POT_OIL, RIGHT - 22, 116, 90, INK, INSET);
	text(SIDE, 60, FACE_TITLE, INK, v->ftp ? "ftp is open" : v->address[0] ? "ftp is closed" : "no network");
	if (v->address[0])
		text_fit(SIDE, 84, 150, FACE_TEXT, 3, INK, v->address);
	else
		paragraph(SIDE, 84, 150, 20, 2, FACE_TEXT, INK, v->trouble ? v->trouble : "");
	if (v->ftp)
		text_fit(SIDE, 104, 150, FACE_QUIET, 2, 0x4A2A1A, "user n password: xbox");
	if (v->ftp_busy)
	{
		snprintf(line, sizeof(line), "%u.%u MB a second", v->ftp_speed / 1024, v->ftp_speed % 1024 * 10 / 1024);
		text(SIDE, 138, FACE_TEXT, 0x5E1A10, line);
		text_fit(SIDE, 158, RIGHT - SIDE, FACE_QUIET, 2, INK, v->ftp_last);
	}
	else if (v->ftp)
	{
		snprintf(line, sizeof(line), v->ftp_people == 1 ? "1 connection" : "%d connections", v->ftp_people);
		text(SIDE, 138, FACE_TEXT, INK, v->ftp_people ? line : "nobody is on");
	}
	border(BORDER_MEANDER, SIDE, RIGHT, 172, 10, 0, INK);
	for (i = 0; i < v->drives; i++)
	{
		y = 206 + i * 36;
		snprintf(line, sizeof(line), "%c", v->drive[i].letter);
		text(SIDE, y + 9, FACE_ROW, INK, line);
		size_words(part, sizeof(part), v->drive[i].free);
		snprintf(line, sizeof(line), "%s free", part);
		text_right(RIGHT, y, FACE_QUIET, INK, line);
		bar(SIDE + 24, y + 5, RIGHT - SIDE - 24, v->drive[i].all - v->drive[i].free, v->drive[i].all);
	}
	if (v->cpu)
		snprintf(line, sizeof(line), "%d MB free   cpu %d   board %d", v->memory, v->cpu, v->board);
	else
		snprintf(line, sizeof(line), "%d MB of memory free", v->memory);
	text_fit(SIDE, 414, RIGHT - SIDE, FACE_QUIET, 2, 0x4A2A1A, line);
}

void pharos_draw(const pharos_view *what, uint32_t now)
{
	static const button normal[] = { { "A", "start" }, { "Y", "art" }, { "X", "fave" }, { "BLACK", "search" }, { "WHITE", "letter" }, { "START", "more" } };
	static const button emulator[] = { { "A", "open" }, { "Y", "art" }, { "X", "fave" }, { "BLACK", "search" }, { "WHITE", "letter" }, { "START", "more" } };
	static const button inside[] = { { "A", "play" }, { "Y", "art" }, { "X", "fave" }, { "BLACK", "search" }, { "START", "emulator" }, { "B", "back" } };
	static const button typing[] = { { "A", "type" }, { "X", "delete" }, { "B", "done" } };
	static const button stop[] = { { "B", "stop" } };

	static int made;

	if (!made)
		wordmark_make("pharos", 0.27f);
	made = 1;
	v = what;
	text_rows(0, HEIGHT);
	grounds(now);
	if (v->looking)
	{
		looking(now);
		buttons(stop, v->can_stop);
		return;
	}
	if (v->room)
	{
		static const button do_it[] = { { "A", "do it" }, { "B", "back" } };

		wordmark(LEFT - 12, 14);
		text(LEFT + 158, 60, FACE_KEY, AMBER, v->version);
		room();
		if (v->notice[0])
			text(LEFT, 456, FACE_TEXT, AMBER, v->notice);
		else
			buttons(do_it, 2);
		return;
	}
	if (v->gallery && v->all->shown_count)
	{
		static const button look[] = { { "A", "start" }, { "X", "fave" }, { "B", "back" } };

		gallery(now);
		buttons(look, 3);
		return;
	}
	header();
	if (v->all->shown_count)
	{
		list_rows();
		side(now);
	}
	else
		nothing();
	if (v->typing)
		letters();
	if (v->notice[0])
		text(LEFT, 456, FACE_TEXT, AMBER, v->notice);
	else if (v->typing)
		buttons(typing, 3);
	else if (v->inside)
		buttons(inside, 6);
	else
		buttons(v->all->shown_count && v->all->list[v->all->shown[v->row]].kind == KIND_EMULATOR ? emulator : normal, 6);
}

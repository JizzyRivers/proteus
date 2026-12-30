/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

PHAROS.C: the list on the left, the picked one on the right. Positions are
pixels of 640x480, for text the line the letters stand on. */

#include "pharos.h"
#include "proteus.h"

#include <stdio.h>
#include <string.h>

enum { LEFT = 48, LIST = 368, SIDE = 392, RIGHT = 592, ROW_TOP = 118, ROW_HIGH = 25, BOTTOM = 424 };

const char *const pharos_shelves[SHELVES] = { "recent", "favourites", "everything", "games", "emulators", "homebrew", "openbor", "apps" };

static const char keys[] = "abcdefghijklmnopqrstuvwxyz0123456789-' \b";

char pharos_key(int key) { return keys[key]; }

static const pharos_view *v;

/* ---------- the edge between the two: a slow wave, and the light that goes round over it */

static void grounds(uint32_t now)
{
	int y;

	rectangle(0, 0, WIDTH, HEIGHT, SHEET);
	rectangle(LIST + 10, 0, WIDTH, BOTTOM, INSET);
	/* two beams, one turn takes 12 seconds */
	y = (int)(now % 12000 * (BOTTOM + 240) / 12000) - 120;
	shape_point(LIST + 10, 46);
	shape_point(WIDTH, (float)y);
	shape_point(WIDTH, (float)y + 90);
	shape_fill(mix(INSET, AMBER, 0.10f));
	rectangle(LIST + 8, 0, LIST + 10, BOTTOM, mix(SHEET, FOAM, 0.25f));
	rectangle(0, BOTTOM, WIDTH, HEIGHT, BAND);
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
		x = (int)text(x, 448, FACE_KEY, AMBER, list[i].key) + 6;
		x = (int)text(x, 448, FACE_TEXT_3, FOAM, list[i].words) + 12;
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
	rectangle(LEFT, 102, LIST - 8, 104, mix(SHEET, FOAM, 0.25f));
}

static void list(void)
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
			disc(LEFT - 1, y + 11, 3.5f, picked ? HANDS : AMBER);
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

static void picture(void)
{
	int x = SIDE + (ART_WIDE - v->art_wide) / 2, y = 40 + (ART_HIGH - v->art_high) / 2, i;

	if (!v->art_wide)
	{
		rectangle(SIDE, 40, RIGHT, 40 + ART_HIGH, mix(INSET, SHEET, 0.5f));
		if (v->ready)
			text(SIDE + 14, 40 + ART_HIGH / 2, FACE_TEXT, QUIET, "no picture");
		return;
	}
	for (i = 0; i < v->art_high; i++)
		memcpy(&canvas[y + i][x], v->art + i * v->art_wide, v->art_wide * 4);
}

static void side(void)
{
	const program *one = &v->all->list[v->all->shown[v->row]];
	char line[90];
	int y = 346;

	picture();
	y += 20 * paragraph(SIDE, y, RIGHT - SIDE, 20, 2, FACE_TEXT, FOAM, v->it.title[0] ? v->it.title : one->name);
	snprintf(line, sizeof(line), "%s%s%s", v->it.year, v->it.year[0] && v->it.genre[0] ? "  " : "", v->it.genre);
	if (line[0])
	{
		text_fit(SIDE, y, RIGHT - SIDE, FACE_QUIET, 2, AMBER, line);
		y += 18;
	}
	if (y < 412)
		text_fit(SIDE, y, RIGHT - SIDE, FACE_QUIET, 2, QUIET, v->it.maker[0] ? v->it.maker : one->folder);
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
static void gallery(void)
{
	const program *one = &v->all->list[v->all->shown[v->row]];
	int x = (WIDTH - v->big_wide) / 2, y = 34 + (BIG_HIGH - v->big_high) / 2, i;
	char line[60];

	rectangle(0, 0, WIDTH, BOTTOM, INSET);
	for (i = 0; i < v->big_high && v->big_wide; i++)
		memcpy(&canvas[y + i][x], v->big + i * v->big_wide, v->big_wide * 4);
	if (v->reading)
		paragraph(LEFT, 60, RIGHT - LEFT, 24, 13, FACE_TEXT, FOAM, v->it.words);
	if (!v->pages)
		text(LEFT, 200, FACE_TITLE, FOAM, "no pictures of this one");
	text_fit(LEFT, 410, 330, FACE_TEXT, 3, FOAM, v->it.title[0] ? v->it.title : one->name);
	if (v->pages)
	{
		snprintf(line, sizeof(line), "%s   %d of %d", v->caption, v->page + 1, v->pages);
		text_right(RIGHT, 410, FACE_TEXT, AMBER, line);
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
	rectangle(LIST + 10, 0, WIDTH, BOTTOM, INSET);
	emblem_pharos(SIDE - 28, 92, 1, now % 12566 * 0.001f);
	/* (its light and its sea go over the edges) */
	rectangle(0, 72, LIST + 8, BOTTOM, SHEET);
	rectangle(LIST + 8, 0, LIST + 10, BOTTOM, mix(SHEET, FOAM, 0.25f));
	rectangle(0, BOTTOM, WIDTH, HEIGHT, BAND);
	text_fit(LEFT, 190, LIST - LEFT - 10, v->inside ? FACE_ACTION : FACE_TITLE, v->inside ? 3 : 1, FOAM, v->inside ? v->inside : "going over the island");
	snprintf(line, sizeof(line), v->inside ? "%d games so far" : "%d found so far", v->found);
	text(LEFT, 220, FACE_ACTION, AMBER, line);
	text_fit(LEFT, 246, LIST - LEFT - 10, FACE_QUIET, 2, QUIET, v->what);
	for (i = 0; i < 8; i++)
		disc(LEFT + 5 + i * 18, 280, i == (int)(now / 150 % 8) ? 5 : 3, i == (int)(now / 150 % 8) ? AMBER : QUIET);
}

void pharos_draw(const pharos_view *what, uint32_t now)
{
	static const button normal[] = { { "A", "start" }, { "Y", "art" }, { "X", "fave" }, { "BLACK", "search" }, { "WHITE", "letter" }, { "START", "scan" } };
	static const button emulator[] = { { "A", "open" }, { "Y", "art" }, { "X", "fave" }, { "BLACK", "search" }, { "WHITE", "letter" }, { "START", "scan" } };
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
	if (v->gallery && v->all->shown_count)
	{
		static const button look[] = { { "A", "start" }, { "X", "fave" }, { "B", "back" } };

		gallery();
		buttons(look, 3);
		return;
	}
	header();
	if (v->all->shown_count)
	{
		list();
		side();
	}
	else
		nothing();
	if (v->typing)
		letters();
	if (v->notice[0])
		text(LEFT, 448, FACE_TEXT, AMBER, v->notice);
	else if (v->typing)
		buttons(typing, 3);
	else if (v->inside)
		buttons(inside, 6);
	else
		buttons(v->all->shown_count && v->all->list[v->all->shown[v->row]].kind == KIND_EMULATOR ? emulator : normal, 6);
}

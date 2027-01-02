/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

PHAROS.C: the list on the left, the picked one on the right. Positions are
pixels of 640x480, for text the line the letters stand on. */

#include "pharos.h"
#include "pottery.h"
#include "proteus.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* the list goes from LEFT to LIST, the clay with the picture from SIDE to RIGHT. A skin can
have them the other way round */
#define LEFT (dress.flip ? 272 : 48)
#define LIST (dress.flip ? 592 : 368)
#define SIDE (dress.flip ? 48 : 392)
#define RIGHT (dress.flip ? 248 : 592)
#define GLAZE_LEFT (dress.flip ? 258 : 0)
#define GLAZE_RIGHT (dress.flip ? WIDTH : 378)
#define CLAY_DARK mix(INSET, 0, 0.1f)
#define CLAY_LIGHT mix(INSET, 0xFFFFFF, 0.17f)
/* START and END: what every tv shows */
enum { START = 48, END = 592, ROW_TOP = 120, ROW_HIGH = 25, BOTTOM = 424 };

static const char keys[KEY_SETS][KEYS_WIDE * KEYS_HIGH + 1] =
{
	"abcdefghijklmnopqrstuvwxyz0123456789-' \b",
	"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_. \b",
	"-_.,()[]{}!#$%&'+=@^~;`0123456789ab    \b"
};

char pharos_key(int set, int key) { return keys[set][key]; }

static const pharos_view *v;

/* ---------- the pot it is all painted on */

/* the marks of the wheel it was made on, n one wave of light that goes over it */
static void clay(uint32_t now, int left, int top, int right, int bottom)
{
	int y, light = (int)(now % 16000 * (bottom - top + 260) / 16000) - 130 + top;

	if (!dress.grain)
	{
		rectangle(left, top, right, bottom, INSET);
		return;
	}
	for (y = top; y < bottom; y++)
	{
		int far = y > light ? y - light : light - y, turn = (y * 7 + y / 9 * 5) % 23;
		uint32_t color = turn < 2 ? mix(INSET, CLAY_DARK, 0.45f) : turn == 9 ? mix(INSET, CLAY_LIGHT, 0.4f) : INSET;

		if (far < 110)
			color = mix(color, CLAY_LIGHT, (110 - far) / 260.0f);
		rectangle(left, y, right, y + 1, color);
	}
}

static void put(const sprite *one, int left, int top)
{
	int x, y;

	for (y = 0; y < one->high; y++)
		for (x = 0; x < one->wide; x++)
		{
			uint32_t dot = one->pixels[y * one->wide + x], solid = dot >> 24;

			if (solid && top + y >= 0 && top + y < HEIGHT && left + x >= 0 && left + x < WIDTH)
				canvas[top + y][left + x] = solid == 255 ? dot & 0xFFFFFF : mix(canvas[top + y][left + x], dot & 0xFFFFFF, solid / 255.0f);
		}
}

/* the shelf whose things are around everything now */
static int shelf_now(void) { return v->inside ? SHELF_KIND + KIND_EMULATOR : v->menu || v->files ? SHELF_KIND + KIND_APP : v->shelf; }

/* a skin has its own picture behind it all */
static const sprite *back(void)
{
	const sprite *own = &dress.backs[shelf_now()];

	return own->pixels ? own : dress.back.pixels ? &dress.back : 0;
}

static void foot(float phase)
{
	rectangle(0, BOTTOM, WIDTH, HEIGHT, BAND);
	border(dress.borders[shelf_now()], 0, WIDTH, BOTTOM - 1, 10, phase, mix(BAND, AMBER, 0.8f));
}

static void grounds(uint32_t now)
{
	int x;

	if (back())
	{
		if (back()->wide < WIDTH || back()->high < HEIGHT)
			rectangle(0, 0, WIDTH, HEIGHT, SHEET);
		put(back(), 0, 0);
		return;
	}
	rectangle(GLAZE_LEFT, 0, GLAZE_RIGHT, BOTTOM, SHEET);
	clay(now, dress.flip ? 0 : GLAZE_RIGHT, 0, dress.flip ? GLAZE_LEFT : WIDTH, BOTTOM);
	/* where the glaze ends: a line of clay, and one of glaze again */
	for (x = 0; x < 2 && dress.lines; x++)
	{
		int at = dress.flip ? GLAZE_LEFT - 4 - x * 3 : GLAZE_RIGHT + 3 + x * 3;

		rectangle(at, 0, at + 1, BOTTOM, INK);
	}
	foot(0);
}

static void logo(void)
{
	if (dress.logo.pixels)
		put(&dress.logo, LEFT, 14);
	else
		wordmark(LEFT - 12, 14);
}

/* the picked row */
static void light_up(int top, int bottom)
{
	if (dress.row.pixels)
		put(&dress.row, LEFT - 10, top);
	else
		rectangle(LEFT - 10, top, LIST + 8, bottom, AMBER);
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
	int i, x = START;

	for (i = 0; i < count; i++)
	{
		x = (int)text(x, 456, FACE_KEY, AMBER, list[i].key) + 6;
		x = (int)text(x, 456, FACE_TEXT_3, dress.foot_words, list[i].words) + 12;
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
		logo();
		text_right(LIST - 8, 60, FACE_TEXT, QUIET, v->clock);
	}
	/* the shelf, with its neighbours */
	x = (int)text(LEFT, 92, FACE_ACTION, AMBER, dress.words[v->shelf]) + 8;
	snprintf(line, sizeof(line), "%d", v->all->shown_count);
	x = (int)text(x, 92, FACE_TEXT, FOAM, line) + 18;
	if (v->search[0] || v->typing)
	{
		snprintf(line, sizeof(line), "\"%s%s\"", v->search, v->typing ? "_" : "");
		text_right(LIST - 8, 92, FACE_TEXT, AMBER, line);
	}
	else
	{
		const char *next = dress.words[(v->shelf + 1) % v->shelves];

		if (x + text_width(FACE_TEXT, next) < LIST - 8)
			text(x, 92, FACE_TEXT, QUIET, next);
	}
	border(dress.borders[v->shelf], LEFT, LIST - 8, 99, 9, 0, AMBER);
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
			light_up(y - 2, y + ROW_HIGH - 2);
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
		int kind = v->inside ? KIND_EMULATOR : one->kind;
		const sprite *thing = &dress.things[kind];

		last = 0;
		if (thing->pixels)
			put(thing, SIDE + (ART_WIDE - thing->wide) / 2, 40 + (ART_HIGH - thing->high) / 2);
		else
			pot(dress.pots[kind], SIDE + ART_WIDE / 2, 290, v->inside || one->kind == KIND_EMULATOR ? 88 : one->kind == KIND_OPENBOR ? 170 : 210, INK, INSET);
		return;
	}
	if (last != one)
	{
		last = one;
		since = now;
	}
	ease(since, now, 900, &grown);
	if (dress.vine)
		window(x, y, x + v->art_wide, y + v->art_high, grown, INK);
	rectangle(x - 3, y - 3, x + v->art_wide + 3, y + v->art_high + 3, INK);
	for (i = 0; i < v->art_high; i++)
		memcpy(&canvas[y + i][x], v->art + i * v->art_wide, v->art_wide * 4);
	if (dress.frame.pixels)
		put(&dress.frame, SIDE + (ART_WIDE - dress.frame.wide) / 2, 40 + (ART_HIGH - dress.frame.high) / 2);
}

static void side(uint32_t now)
{
	const program *one = &v->all->list[v->all->shown[v->row]];
	char line[90];
	int y = 352;

	picture(now);
	y += 20 * paragraph(SIDE, y, RIGHT - SIDE, 20, 2, FACE_TEXT, dress.clay_words, v->it.title[0] ? v->it.title : one->name);
	snprintf(line, sizeof(line), "%s%s%s", v->it.year, v->it.year[0] && v->it.genre[0] ? "  " : "", v->it.genre);
	if (line[0])
	{
		text_fit(SIDE, y, RIGHT - SIDE, FACE_QUIET, 2, dress.clay_red, line);
		y += 18;
	}
	if (y < 414)
		text_fit(SIDE, y, RIGHT - SIDE, FACE_QUIET, 2, dress.clay_quiet, v->it.maker[0] ? v->it.maker : one->folder);
}

static void letters(void)
{
	const char *set = keys[v->keys];
	int i;

	for (i = 0; i < KEYS_WIDE * KEYS_HIGH; i++)
	{
		char key[8] = { set[i] };
		int x = LEFT + i % KEYS_WIDE * 32, y = 284 + i / KEYS_WIDE * 31;

		if (set[i] == ' ')
			strcpy(key, "sp");
		else if (set[i] == '\b')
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

	if (!back())
		clay(now, 0, 0, WIDTH, BOTTOM);
	if (last_page != v->page || last != v->big)
		since = now;
	last_page = v->page, last = v->big_wide ? v->big : 0;
	ease(since, now, 1100, &grown);
	if (v->big_wide)
	{
		if (dress.vine)
			window(x, y, x + v->big_wide, y + v->big_high, grown, INK);
		rectangle(x - 3, y - 3, x + v->big_wide + 3, y + v->big_high + 3, INK);
	}
	for (i = 0; i < v->big_high && v->big_wide; i++)
		memcpy(&canvas[y + i][x], v->big + i * v->big_wide, v->big_wide * 4);
	if (v->reading)
		paragraph(START, 60, END - START, 24, 13, FACE_TEXT, dress.clay_words, v->it.words);
	if (!v->pages)
		{
		pot(dress.pots[one->kind], WIDTH / 2, 330, one->kind == KIND_EMULATOR ? 160 : 260, INK, INSET);
		text(START, 380, FACE_TITLE, dress.clay_words, "no pictures of this one");
	}
	text_fit(START, 414, 330, FACE_TEXT, 3, dress.clay_words, v->it.title[0] ? v->it.title : one->name);
	if (v->pages)
	{
		snprintf(line, sizeof(line), "%s   %d of %d", v->caption, v->page + 1, v->pages);
		text_right(END, 414, FACE_TEXT, dress.clay_red, line);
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

	if (!back())
	{
		emblem_pharos(SIDE - 28, 92, 1, now % 12566 * 0.001f);
		/* (its light and its sea go over the edges) */
		rectangle(GLAZE_LEFT, 0, GLAZE_RIGHT, BOTTOM, SHEET);
		foot(now * 0.03f);
	}
	logo();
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

/* one line of a menu or of the files */
static void line_at(int i, const char *name, const char *state, int picked, int marked)
{
	int y = ROW_TOP + i * ROW_HIGH, right = LIST - 6;

	if (picked)
		light_up(y - 2, y + ROW_HIGH - 2);
	if (marked)
		disc(LEFT - 1, y + 11, 3.5f, picked ? HANDS : AMBER);
	if (state)
	{
		right -= (int)text_width(FACE_STATE, state);
		text(right, y + 17, FACE_STATE, picked ? INK : AMBER, state);
		right -= 10;
	}
	text_fit(LEFT + 9, y + 17, right - LEFT - 9, FACE_ROW, 4, picked ? INK : FOAM, name);
}

/* the first one that shows, so that row is in it */
static int top_row(int row, int count, int rows)
{
	static int first;

	first = row < first ? row : row >= first + rows ? row - rows + 1 : first;
	first = first > count - rows ? count - rows : first;
	return first = first < 0 ? 0 : first;
}

static void title(const char *words, const char *more)
{
	logo();
	text_right(LIST - 8, 60, FACE_TEXT, QUIET, v->clock);
	text_fit(LEFT, 92, LIST - LEFT - 8 - (more ? (int)text_width(FACE_TEXT, more) + 12 : 0), FACE_ACTION, 3, AMBER, words);
	if (more)
		text_right(LIST - 8, 92, FACE_TEXT, FOAM, more);
	border(BORDER_LOTUS, LEFT, LIST - 8, 99, 9, 0, AMBER);
}

static void menu(void)
{
	int i, first = top_row(v->menu_row, v->menu_rows, MENU_ROWS);

	title(v->menu_title, 0);
	for (i = 0; i < MENU_ROWS && first + i < v->menu_rows; i++)
		line_at(i, v->menu[first + i].name, v->menu[first + i].state, first + i == v->menu_row, 0);
	if (v->menu[v->menu_row].why)
		paragraph(LEFT + 9, 390, LIST - LEFT - 16, 19, 2, FACE_TEXT, QUIET, v->menu[v->menu_row].why);
}

static void bytes_words(char *words, int size, uint64_t bytes)
{
	if (bytes < 1024)
		snprintf(words, size, "%u", (unsigned)bytes);
	else if (bytes < 10u << 20)
		snprintf(words, size, "%u KB", (unsigned)(bytes >> 10));
	else
		size_words(words, size, (unsigned)(bytes >> 20));
}

static void job(int y)
{
	static const char *const doing[] = { "copying", "moving", "deleting" };
	const work *w = v->job;
	char line[60];

	text(SIDE, y, FACE_ACTION, dress.clay_red, w->stop ? "stopping" : doing[w->what]);
	text_fit(SIDE, y + 22, RIGHT - SIDE, FACE_QUIET, 2, dress.clay_words, w->name);
	if (w->what == WORK_DELETE)
		bar(SIDE, y + 32, RIGHT - SIDE, w->files, w->all_files);
	else
		bar(SIDE, y + 32, RIGHT - SIDE, (unsigned)(w->bytes >> 12), (unsigned)(w->all_bytes >> 12));
	snprintf(line, sizeof(line), "%u of %u", (unsigned)w->files, (unsigned)w->all_files);
	text(SIDE, y + 60, FACE_QUIET, dress.clay_words, line);
}

/* the mods. Nobody can do anything else then, so it goes over the drives */
static void doing(uint32_t now)
{
	pot(POT_OIL, RIGHT - 22, 116, 90, INK, INSET);
	text(SIDE, 60, FACE_TITLE, dress.clay_words, "one moment");
	text_fit(SIDE, 206, RIGHT - SIDE, FACE_ACTION, 3, dress.clay_red, v->doing);
	paragraph(SIDE, 230, RIGHT - SIDE, 20, 2, FACE_TEXT, dress.clay_words, v->doing_what);
	border(BORDER_MEANDER, SIDE, RIGHT, 172, 10, 0, INK);
	if (v->doing_percent >= 0)
		bar(SIDE, 270, RIGHT - SIDE, v->doing_percent, 100);
	else
		bar(SIDE, 270, RIGHT - SIDE, now / 20 % 100, 100);
}

static void files(void)
{
	const manager *all = v->files;
	int i, first = top_row(all->row, all->count, PHAROS_ROWS);
	char line[60], part[24];

	snprintf(line, sizeof(line), "%d", all->count);
	title(all->path[0] ? all->path : "the drives", line);
	for (i = 0; i < PHAROS_ROWS && first + i < all->count; i++)
	{
		const entry *one = &all->list[first + i];

		bytes_words(part, sizeof(part), one->size);
		line_at(i, one->name, one->folder ? all->path[0] ? "/" : 0 : part, first + i == all->row, one->marked);
	}
	if (!all->count)
		text(LEFT, 170, FACE_TITLE, FOAM, "nothing in here");
	/* the clay */
	pot(POT_JUG, RIGHT - 24, 116, 90, INK, INSET);
	text(SIDE, 60, FACE_TITLE, dress.clay_words, "files");
	if (all->marked)
	{
		snprintf(line, sizeof(line), "%d marked", all->marked);
		text(SIDE, 84, FACE_TEXT, dress.clay_words, line);
	}
	if (all->count)
		paragraph(SIDE, 146, RIGHT - SIDE, 20, 2, FACE_TEXT, dress.clay_words, all->list[all->row].name);
	border(BORDER_MEANDER, SIDE, RIGHT, 182, 10, 0, INK);
	if (v->job)
		job(222);
	else if (v->waiting)
	{
		snprintf(line, sizeof(line), v->waiting == 1 ? "1 thing in hand" : "%d things in hand", v->waiting);
		text(SIDE, 222, FACE_ACTION, dress.clay_red, line);
		paragraph(SIDE, 246, RIGHT - SIDE, 20, 3, FACE_TEXT, dress.clay_words, v->waiting_move ? "go where it has to be, START, move it here" : "go where it has to be, START, copy it here");
	}
	for (i = 0; i < v->drives; i++)
		if (all->path[0] ? v->drive[i].letter == all->path[0] : all->count && v->drive[i].letter == all->list[all->row].name[0])
		{
			size_words(part, sizeof(part), v->drive[i].free);
			snprintf(line, sizeof(line), "%c: %s free", v->drive[i].letter, part);
			text(SIDE, 396, FACE_QUIET, dress.clay_words, line);
			bar(SIDE, 404, RIGHT - SIDE, v->drive[i].all - v->drive[i].free, v->drive[i].all);
		}
}

/* how the xbox is */
static void console(void)
{
	char line[90], part[24];
	int i, y;

	pot(POT_OIL, RIGHT - 22, 116, 90, INK, INSET);
	text(SIDE, 60, FACE_TITLE, dress.clay_words, v->ftp ? "ftp is open" : v->address[0] ? "ftp is closed" : "no network");
	if (v->address[0])
		text_fit(SIDE, 84, 150, FACE_TEXT, 3, dress.clay_words, v->address);
	else
		paragraph(SIDE, 84, 150, 20, 2, FACE_TEXT, dress.clay_words, v->trouble ? v->trouble : "");
	if (v->ftp)
		text_fit(SIDE, 104, 150, FACE_QUIET, 2, dress.clay_quiet, v->login);
	if (v->ftp_busy)
	{
		snprintf(line, sizeof(line), "%u.%u MB a second", v->ftp_speed / 1024, v->ftp_speed % 1024 * 10 / 1024);
		text(SIDE, 138, FACE_TEXT, dress.clay_red, line);
		text_fit(SIDE, 158, RIGHT - SIDE, FACE_QUIET, 2, dress.clay_words, v->ftp_last);
	}
	else if (v->ftp)
	{
		snprintf(line, sizeof(line), v->ftp_people == 1 ? "1 connection" : "%d connections", v->ftp_people);
		text(SIDE, 138, FACE_TEXT, dress.clay_words, v->ftp_people ? line : "nobody is on");
	}
	border(BORDER_MEANDER, SIDE, RIGHT, 172, 10, 0, INK);
	for (i = 0; i < v->drives; i++)
	{
		y = 206 + i * 36;
		snprintf(line, sizeof(line), "%c", v->drive[i].letter);
		text(SIDE, y + 9, FACE_ROW, dress.clay_words, line);
		size_words(part, sizeof(part), v->drive[i].free);
		snprintf(line, sizeof(line), "%s free", part);
		text_right(RIGHT, y, FACE_QUIET, dress.clay_words, line);
		bar(SIDE + 24, y + 5, RIGHT - SIDE - 24, v->drive[i].all - v->drive[i].free, v->drive[i].all);
	}
	if (v->cpu)
		snprintf(line, sizeof(line), "%d MB free   cpu %d   board %d", v->memory, v->cpu, v->board);
	else
		snprintf(line, sizeof(line), "%d MB of memory free", v->memory);
	text_fit(SIDE, 414, RIGHT - SIDE, FACE_QUIET, 2, dress.clay_quiet, line);
}

static void typed(void)
{
	char line[INPUT_SIZE + 2];

	rectangle(LEFT - 10, 214, LIST + 8, BOTTOM - 4, SHEET);
	text(LEFT, 236, FACE_TEXT, AMBER, v->input_for);
	snprintf(line, sizeof(line), "%s_", v->input);
	text_fit(LEFT, 264, LIST - LEFT, FACE_ROW, 4, FOAM, line);
	letters();
}

static void question(void)
{
	static const button yes_no[] = { { "A", "yes" }, { "B", "no" } };

	rectangle(100, 150, 540, 310, INK);
	rectangle(104, 154, 536, 306, INSET);
	border(BORDER_MEANDER, 116, 524, 164, 10, 0, INK);
	text_fit(124, 212, 392, FACE_TITLE, 1, dress.clay_words, v->ask);
	paragraph(124, 242, 392, 22, 3, FACE_TEXT, dress.clay_words, v->ask_words);
	rectangle(0, BOTTOM + 9, WIDTH, HEIGHT, BAND);
	buttons(yes_no, 2);
}

static void code(void)
{
	static const button stop[] = { { "B", "stop" } };

	rectangle(100, 150, 540, 310, INK);
	rectangle(104, 154, 536, 306, INSET);
	border(BORDER_MEANDER, 116, 524, 164, 10, 0, INK);
	text_fit(124, 212, 392, FACE_TITLE, 1, dress.clay_words, v->code_title);
	paragraph(124, 238, 392, 20, 2, FACE_TEXT, dress.clay_words, v->code_words);
	text_fit(124, 292, 392, FACE_BIG, 1, dress.clay_red, v->code);
	rectangle(0, BOTTOM + 9, WIDTH, HEIGHT, BAND);
	buttons(stop, 1);
}

/* it goes round slowly, so nothing burns in */
static void saver(uint32_t now)
{
	float t = now % 6283185 * 0.001f, size = 1.5f;

	rectangle(0, 0, WIDTH, HEIGHT, 0);
	name_eye(320 + 190 * sinf(t * 0.11f) - 50 * size, 240 + 120 * sinf(t * 0.17f) - 50 * size, size);
}

void pharos_dress(void) { wordmark_make("pharos", 0.27f); }

void pharos_draw(const pharos_view *what, uint32_t now)
{
	static const button normal[] = { { "A", "start" }, { "BACK", "mods" }, { "Y", "art" }, { "X", "fave" }, { "BLACK", "search" }, { "START", "more" } };
	static const button emulator[] = { { "A", "open" }, { "Y", "art" }, { "X", "fave" }, { "BLACK", "search" }, { "WHITE", "letter" }, { "START", "more" } };
	static const button inside[] = { { "A", "play" }, { "Y", "art" }, { "X", "fave" }, { "BLACK", "search" }, { "START", "emulator" }, { "B", "back" } };
	static const button typing[] = { { "A", "type" }, { "X", "delete" }, { "Y", "Aa#" }, { "START", "done" }, { "B", "back" } };
	static const button searching[] = { { "A", "type" }, { "X", "delete" }, { "B", "done" } };
	static const button stop[] = { { "B", "stop" } };

	v = what;
	if (v->saver)
	{
		text_rows(0, HEIGHT);
		saver(now);
		return;
	}
	text_rows(0, HEIGHT);
	grounds(now);
	if (v->looking)
	{
		looking(now);
		buttons(stop, v->can_stop);
		return;
	}
	if (v->menu || v->files)
	{
		static const button do_it[] = { { "A", "do it" }, { "B", "back" } };
		static const button file_keys[] = { { "A", "open" }, { "X", "mark" }, { "START", "do something" }, { "B", "up" } };

		if (v->menu)
			menu();
		else
			files();
		if (v->doing)
			doing(now);
		else if (v->menu || !v->files)
			console();
		if (v->typing)
			typed();
		if (v->notice[0])
			text(START, 456, FACE_TEXT, AMBER, v->notice);
		else if (v->doing)
			buttons(stop, v->doing_stop);
		else if (v->typing)
			buttons(typing, 4);
		else if (v->menu)
			buttons(do_it, 2);
		else
			buttons(file_keys, 4);
		if (v->code)
			code();
		if (v->ask)
			question();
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
		text(START, 456, FACE_TEXT, AMBER, v->notice);
	else if (v->typing)
		buttons(searching, 3);
	else if (v->inside)
		buttons(inside, 6);
	else
		buttons(v->all->shown_count && v->all->list[v->all->shown[v->row]].kind == KIND_EMULATOR ? emulator : normal, 6);
	if (v->ask)
		question();
}

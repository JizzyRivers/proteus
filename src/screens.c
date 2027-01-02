/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

SCREENS.C: the menu on the left, Proteus on the right. Positions are pixels of
640x480, for text the line the letters stand on. */

#include "proteus.h"
#include "screens.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

enum
{
	LEFT = 48, RIGHT = 592, MENU = 338, ROOM = 290,
	ROWS = 8, ROW_TOP = 132, ROW_HIGH = 25, ACTION_HIGH = 36,
	GONE = 0x9FA08C
};

static const view *v;
static uint32_t clock_now;

/* ---------- him */

int screen_shape(int percent)
{
	static const int starts[SHAPES] = { 0, 2, 18, 34, 50, 66, 82 };
	int shape;

	if (percent >= 98)
		return MAN;
	for (shape = SHAPES - 1; shape > 0 && percent < starts[shape]; shape--)
		;
	return shape;
}

/* he turns into the one that belongs here, from whatever he is at that moment */
static const proteus *him(int shape)
{
	static proteus from, shown;
	static int now_shape = -1;
	static uint32_t since;
	uint32_t passed = clock_now - since, time = v->unpacking ? 700 : 420;
	float t;

	if (now_shape < 0)
	{
		shown = proteus_shapes[shape];
		now_shape = shape;
		since = clock_now - 1000;
	}
	else if (shape != now_shape)
	{
		from = shown;
		now_shape = shape;
		since = clock_now;
		passed = 0;
	}
	if (passed < time)
	{
		t = (float)passed / time;
		proteus_between(&from, &proteus_shapes[shape], t * t * (3 - 2 * t), &shown);
	}
	else
		shown = proteus_shapes[shape];
	return &shown;
}

static float open_eye(void)
{
	return clock_now % 5300 < 110 || clock_now % 7900 < 110 ? 0.12f : 1;
}

/* the cursor goes 45% of the way that is left every 1/15 second */
static float glide(float to, int id)
{
	static float at;
	static int last_id = -1;
	static uint32_t before;
	float passed = (clock_now - before) * 0.001f;

	before = clock_now;
	if (id != last_id || passed > 0.5f)
		at = to;
	last_id = id;
	at += (to - at) * (1 - powf(0.55f, passed * 15));
	if (fabsf(to - at) < 0.5f)
		at = to;
	return at;
}

/* ---------- what every screen has */

static void picture(const proteus *shape, float look_x, float look_y, float dx, float dy)
{
	sway((clock_now % 62832) * 0.002f);
	rectangle(330, 0, WIDTH, 424, proteus_ground(shape));
	head(shape, dx, dy, look_x, look_y, open_eye());
	sheet();
}

typedef struct { const char *key, *words; } button;

static int key(int x, const char *name)
{
	static const float sizes[6] = { 1, 0.92f, 1.06f, 0.95f, 1.03f, 0.94f };
	corner points[6];
	point line[48];
	int i, n;

	if (name[1])
		return (int)text(x, 415, FACE_KEY, FOAM, name) + 6;
	for (i = 0; i < 6; i++)
	{
		points[i].x = x + 11 + 12 * cosf(i * 1.0471976f) * sizes[i];
		points[i].y = 408 + 12 * sinf(i * 1.0471976f) * sizes[i];
		points[i].corner = 0;
	}
	n = outline(points, 6, 8, line);
	for (i = 0; i < n; i++)
		shape_point(line[i].x, line[i].y);
	shape_fill(FOAM);
	text(x + 11 - (int)(text_width(FACE_KEY, name) / 2 + 0.5f), 415, FACE_KEY, SHEET, name);
	return x + 28;
}

static void buttons(const button *list, int count)
{
	int i, x = LEFT;

	for (i = 0; i < count; i++)
	{
		x = key(x, list[i].key);
		x = (int)text(x, 415, FACE_TEXT_2, FOAM, list[i].words) + 14;
	}
	x = key(x, "Y");
	x = (int)text(x, 415, FACE_TEXT_2, FOAM, v->muted ? "music on" : "mute") + 14;
	if ((v->screen == GAMES || v->screen == GAME) && v->room[0] && x + text_width(FACE_QUIET, v->room) <= RIGHT)
		text_right(RIGHT, 415, FACE_QUIET, QUIET, v->room);
}

/* the line at the bottom, 75 pixels a second */
static void scroller(void)
{
	static const char *const words[] =
	{
		"PROTEUS NOMAD. he lives next to whatever dash u got.   ",
		"proteus is the old man of the sea, he turns into a lion, a serpent, a leopard, a boar, water and a tree. hold on n he tells u the truth.          ",
		"your original is always kept, switch back whenever u want.          ",
		"the tune is the song of seikilos, carved in stone near ephesus some 1900 years ago. oldest whole song there is.          ",
		"thanks to nrgst183, team resurgent, xboxdev + everybody still making stuff for this box.          "
	};
	static int widths[5], total;
	char line[80];
	int i, x;

	/* (news stays where it can be read) */
	if (v->link.getting[0])
	{
		if (v->link.got > 0)
			snprintf(line, sizeof(line), "getting %s, %d%%. u can go on", v->link.getting, v->link.got);
		else
			snprintf(line, sizeof(line), "getting %s. u can go on", v->link.getting);
		text(LEFT, 444, FACE_TEXT, AMBER, line);
		return;
	}
	if (v->news_line[0])
	{
		text_fit(LEFT, 444, 560, FACE_TEXT, 3, AMBER, v->news_line);
		return;
	}
	if (v->newest[0] && v->screen != NEWS)
	{
		snprintf(line, sizeof(line), v->later ? "proteus %s waits here, it asks again the next time"
			: "proteus %s is out, get it where u got this one", v->newest);
		text(LEFT, 444, FACE_TEXT, AMBER, line);
		return;
	}
	if (v->link.trouble[0])
	{
		text(LEFT, 444, FACE_TEXT, AMBER, v->link.trouble);
		return;
	}
	if (!total)
		for (i = 0; i < 5; i++)
			total += widths[i] = (int)(text_width(FACE_TEXT, words[i]) + 0.5f);
	x = LEFT - (int)((uint64_t)clock_now * 75 / 1000 % total);
	for (i = 0; x < WIDTH; x += widths[i], i = (i + 1) % 5)
		if (x + widths[i] > 0)
			text(x, 444, FACE_TEXT, AMBER, words[i]);
}

static void finish(const button *list, int count)
{
	wordmark(40, 26);
	text_right(330, 122, FACE_KEY, AMBER, v->version);
	if (v->screen == GAMES)
		text(LEFT, 122, FACE_QUIET, AMBER, "right: the store");
	buttons(list, count);
	scroller();
}

static void rule(int y) { rectangle(LEFT, y, MENU, y + 2, mix(SHEET, FOAM, 0.25f)); }

/* a folder on two lines at most: the middle of it goes first, never the drive
or the last folder. How many lines it took */
static int folder(int y, const char *path, int most)
{
	const char *part[32];
	char line[2][160];
	int size[32], parts = 0, drop, i, lines, first, last;

	while (parts < 32)
	{
		const char *end = strchr(path, '\\');

		part[parts] = path;
		size[parts++] = end ? (int)(end + 1 - path) : (int)strlen(path);
		if (!end)
			break;
		path = end + 1;
	}
	for (drop = 0; ; drop++)
	{
		first = parts / 2 - drop / 2;
		first = first < 1 ? 1 : first;
		last = first + drop < parts - 1 ? first + drop : parts - 1;
		if (!drop)
			first = last = parts;
		lines = 0;
		line[0][0] = 0;
		for (i = 0; i < parts && lines < most; i++)
		{
			char piece[160];

			if (i == first)
			{
				snprintf(piece, sizeof(piece), "...\\");
				i = last - 1;
			}
			else
				snprintf(piece, sizeof(piece), "%.*s", size[i], part[i]);
			if (line[lines][0] && (strlen(line[lines]) + strlen(piece) >= sizeof(line[0])
				|| text_width(FACE_QUIET, line[lines]) + text_width(FACE_QUIET, piece) > ROOM))
			{
				if (++lines == most)
					break;
				line[lines][0] = 0;
			}
			strcat(line[lines], piece);
		}
		if (lines < most)
			break;
		if (drop >= parts)
		{
			/* even the last folder is too long: text_fit cuts it */
			snprintf(line[0], sizeof(line[0]), "%.*s...\\", size[0], part[0]);
			lines = most - 1;
			strcpy(line[1], line[0]);
			snprintf(line[lines] + strlen(line[lines]) * !lines, 80, "%s", part[parts - 1]);
			break;
		}
	}
	lines = lines < most ? lines + 1 : most;
	for (i = 0; i < lines; i++)
		text_fit(LEFT, y + i * 19, ROOM, FACE_QUIET, 2, QUIET, line[i]);
	return lines;
}

/* on as many lines as it needs, two at most */
static void sentence(int y, const char *words)
{
	char first[80];
	int length = (int)strlen(words), end;

	if (text_width(FACE_TEXT, words) <= ROOM)
	{
		text(LEFT, y, FACE_TEXT, FOAM, words);
		return;
	}
	for (end = length; end > 0; end--)
	{
		if (words[end] != ' ')
			continue;
		snprintf(first, sizeof(first), "%.*s", end, words);
		if (text_width(FACE_TEXT, first) <= ROOM)
			break;
	}
	if (end <= 0)
	{
		text_fit(LEFT, y, ROOM, FACE_TEXT, 3, FOAM, words);
		return;
	}
	text(LEFT, y, FACE_TEXT, FOAM, first);
	text_fit(LEFT, y + 22, ROOM, FACE_TEXT, 3, FOAM, words + end + 1);
}

/* ---------- the screens */

static const char *state_words(const recomp_install *install)
{
	switch (install->state)
	{
	case INSTALL_READY: return "ready";
	case INSTALL_OLD: return "needs an update";
	case INSTALL_RETAIL: return "not set up yet";
	case INSTALL_PACKED: return "no space in the image";
	default: return "not a version it knows";
	}
}

/* he counts his seals, as in the odyssey: one comes up for every game */
static void draw_looking(void)
{
	static const button list[] = { { "B", "stop" } };
	static float seals;
	static uint32_t before;
	float passed = (clock_now - before) / 350.0f;
	const proteus *shape = him(MAN);
	char line[40];
	int row, i;

	before = clock_now;
	seals = v->found < seals || passed > 3 ? 0 : seals + passed;
	seals = seals > v->found ? v->found : seals;
	picture(shape, -6, 4, 0, 0);
	beard(shape);
	for (row = 0; row < 2; row++)
	{
		int y = 300 + row * 56, page = v->found > 10 ? (v->found - 1) / 10 * 10 : 0;

		for (i = 0; i < 5; i++)
		{
			float up = seals - page - row * 5 - i;

			if (up > 0)
				seal(50 + i * 58, y - 1 + (1 - (up > 1 ? 1 : up)) * 34, 0.46f, up <= 1 ? 1 : 0);
		}
		rectangle(LEFT, y, MENU, y + 18, INSET);
		rectangle(LEFT, y + 18, MENU, y + 36, SHEET);
	}
	text(LEFT, 172, FACE_TITLE, FOAM, "looking for your games");
	snprintf(line, sizeof(line), "%d found so far", v->found);
	text(LEFT, 200, FACE_ACTION, AMBER, line);
	folder(224, v->what, 1);
	finish(list, v->can_stop);
}

static void draw_none(void)
{
	static const button list[] = { { "A", "again" }, { "X", "images" }, { "BLACK", "patches" }, { "WHITE", "harbor" } };
	const proteus *shape = him(TREE);
	int i;

	picture(shape, -4, 3, 0, 0);
	beard(shape);
	if (!v->recomps)
	{
		text(LEFT, 176, FACE_BIG, AMBER, "nothing in here");
		sentence(206, "the recomps folder next to the launcher is empty. install it again");
	}
	else
	{
		int most = v->recomps > 7 ? 6 : v->recomps;
		char line[90];

		text(LEFT, 176, FACE_BIG, AMBER, v->halfway ? "stopped halfway" : v->seen ? "none he knows" : "no games found");
		if (v->seen)
			snprintf(line, sizeof(line), "looked on %s. %d other thing%s there, but none of these:", v->looked, v->seen, v->seen == 1 ? "" : "s");
		else
			snprintf(line, sizeof(line), "looked on %s. put ur own copy of one of these in E:\\Games:", v->looked);
		sentence(204, line);
		for (i = 0; i < most; i++)
			text_fit(LEFT, 256 + i * 19, ROOM, FACE_TEXT, 3, AMBER, v->list[i].name);
		if (most < v->recomps)
		{
			snprintf(line, sizeof(line), "n %d more", v->recomps - most);
			text(LEFT, 256 + i * 19, FACE_TEXT, QUIET, line);
		}
		text_fit(LEFT, 388, ROOM, FACE_QUIET, 2, QUIET, "a folder, a .cci or a .iso, all good");
	}
	finish(list, 4);
}

static void bad_ones(int y)
{
	char line[48];

	snprintf(line, sizeof(line), "%d recomp%s could not be read", v->bad, v->bad == 1 ? "" : "s");
	text_fit(LEFT, y, ROOM, FACE_TEXT, 3, AMBER, line);
}

static const button home_buttons[] = { { "A", "open" }, { "X", "search" }, { "BLACK", "patches" }, { "WHITE", "harbor" } };

/* the version there is here, and the one that is out */
static void version_words(char *line, int size, const char *before, const recomp *mine)
{
	snprintf(line, size, "%s%s%s%s%s", before, mine->version, mine->newest[0] ? ", but " : "", mine->newest,
		mine->newest[0] ? " is out" : "");
}

static void draw_home(void)
{
	const recomp_install *install = &v->installs[0];
	const recomp *mine = &v->list[install->recomp];
	const proteus *shape = him(MAN);
	char line[60];

	picture(shape, -4, 1, 0, 0);
	slot(150, 194, proteus_ground(shape));
	beard(shape);
	text_fit(LEFT, 181, ROOM, FACE_NAME, 4, INK, mine->name);
	text_fit(LEFT, 232, ROOM, FACE_TITLE, 1, FOAM, mine->play);
	text_fit(LEFT, 258, ROOM, FACE_TEXT, 3, AMBER, install->state != INSTALL_READY ? state_words(install)
		: install->on ? "on, your dashboard starts it" : "off, your dashboard starts the original");
	version_words(line, sizeof(line), "version ", mine);
	text_fit(LEFT, 280, ROOM, FACE_TEXT, 3, mine->newest[0] ? AMBER : FOAM, line);
	folder(302, install->folder, 2);
	rule(340);
	if (v->bad)
		bad_ones(366);
	else
		text_fit(LEFT, 366, ROOM, FACE_TEXT, 3, v->resting ? AMBER : QUIET, v->resting ? "all stock now. START puts em back"
			: "1 game found. START: back to stock");
	finish(home_buttons, 4);
}

static void draw_list(void)
{
	static const char *const short_words[] = { "not supported", "not set up", "update", "", "packed" };
	const recomp_install *install = &v->installs[v->row];
	const recomp *mine = &v->list[install->recomp];
	static int first;
	float at;
	int pass, i, look;
	const proteus *shape = him(MAN);
	char line[100];

	first = v->row < first ? v->row : v->row >= first + ROWS ? v->row - ROWS + 1 : first;
	first = first + ROWS > v->found ? (v->found > ROWS ? v->found - ROWS : 0) : first;
	at = glide(ROW_TOP + (v->row - first) * ROW_HIGH, GAMES);
	look = (int)(at - 190) / 30;
	picture(shape, -4, look < -3 ? -3 : look > 4 ? 4 : look, 0, 0);
	slot(at, at + ROW_HIGH + 2, proteus_ground(shape));
	beard(shape);
	/* light letters, and dark ones only inside the slot */
	for (pass = 0; pass < 2; pass++)
	{
		if (pass)
			text_rows((int)(at + 0.5f), (int)(at + 0.5f) + ROW_HIGH + 2);
		for (i = first; i < v->found && i < first + ROWS; i++)
		{
			const recomp_install *one = &v->installs[i];
			const char *words = one->state == INSTALL_READY && v->list[one->recomp].newest[0] ? "new one out"
				: one->state == INSTALL_READY && !one->on ? "off" : short_words[one->state];
			int y = ROW_TOP + (i - first) * ROW_HIGH + 20, width = (int)text_width(FACE_STATE, words);
			uint32_t quiet = mix(FOAM, SHEET, 0.45f);

			text_fit(LEFT, y, ROOM - (width ? width + 10 : 0), FACE_ROW, 4,
				pass ? INK : one->state == INSTALL_UNKNOWN ? quiet : FOAM, v->list[one->recomp].name);
			text_right(MENU, y, FACE_STATE, pass ? INK : one->state == INSTALL_UNKNOWN ? quiet : AMBER, words);
		}
	}
	text_rows(0, HEIGHT);
	rule(340);
	if (v->bad && v->row == v->found - 1)
		bad_ones(364);
	else
	{
		if (mine->newest[0])
			snprintf(line, sizeof(line), "%s %s is out", mine->play, mine->newest);
		else
			snprintf(line, sizeof(line), "%s %s, %s", mine->play, mine->version, state_words(install));
		text_fit(LEFT, 364, ROOM, FACE_TEXT, 3, mine->newest[0] ? AMBER : FOAM, line);
	}
	if (v->resting)
		text_fit(LEFT, 387, ROOM, FACE_TEXT, 3, AMBER, "all stock now. START puts em back");
	else
		folder(387, install->folder, 1);
	finish(home_buttons, 4);
}

static void draw_actions(int top, uint32_t color, const proteus *shape)
{
	static const char *const names[ACTIONS] = { "unpack it", "set up ", "play ", "play the original", "switch to ", "remove " };
	const recomp_install *install = &v->installs[v->chosen];
	const recomp *mine = &v->list[install->recomp];
	int high = v->action_count * ACTION_HIGH > 350 - top ? (350 - top) / v->action_count : ACTION_HIGH;
	int pass, i;
	float at = 0;
	char line[80];

	if (v->action_count)
	{
		at = glide(top + v->row * high, 100 + v->outcome * 10 + v->action_count);
		slot(at, at + high - 2, color);
	}
	if (shape)
		beard(shape);
	else
		bare_line();
	for (pass = 0; pass < 2; pass++)
	{
		if (pass)
			text_rows((int)(at + 0.5f), (int)(at + 0.5f) + high - 2);
		for (i = 0; i < v->action_count; i++)
		{
			int action = v->actions[i];

			snprintf(line, sizeof(line), "%s%s",
				action == SET_UP && install->state == INSTALL_OLD ? "update " : names[action],
				action == PLAY_RETAIL || action == UNPACK ? ""
					: action == SWITCH && install->on ? "the original" : mine->play);
			text_fit(LEFT, top + i * high + high / 2 + 6 - (high < 26), ROOM, high < 26 ? FACE_TEXT : FACE_ACTION, 3, pass ? INK : FOAM, line);
		}
	}
	text_rows(0, HEIGHT);
}

static void draw_game(void)
{
	static const button list[] = { { "A", "pick" }, { "B", "back" }, { "BACK", "exit" }, { "X", "info" } };
	/* where the drops start, and how long they are */
	static const short drops[6][3] =
		{ {502,190,40}, {536,232,58}, {576,212,34}, {548,272,30}, {480,262,26}, {470,352,30} };
	const recomp_install *install = &v->installs[v->chosen];
	const recomp *mine = &v->list[install->recomp];
	const proteus *shape = him(v->outcome ? MAN : BOAR);
	char line[80];
	int i, y;

	if (v->outcome == WENT_WRONG)
	{
		/* he turned to water and ran out between the fingers */
		sway((clock_now % 62832) * 0.002f);
		rectangle(330, 0, WIDTH, 424, GONE);
		hands(&proteus_shapes[MAN], 0.35f, -20, -10);
		for (i = 0; i < 6; i++)
		{
			float t = ((clock_now + i * 370) % 1400) / 1400.0f, size = t < 0.2f ? t * 5 : 1;

			drop(drops[i][0], drops[i][1] - 20 + t * t * 150, drops[i][2] * size);
		}
		sheet();
		draw_actions(268, GONE, NULL);
		text_fit(LEFT, 196, ROOM, FACE_BIG, 1, AMBER, v->title);
		sentence(224, v->notice);
	}
	else
	{
		picture(shape, -4, 1, 0, 0);
		draw_actions(234, proteus_ground(shape), shape);
		if (v->outcome)
		{
			hands(shape, 1, 8, -26);
			text_fit(LEFT, 196, ROOM, FACE_BIG, 1, AMBER, v->title);
			text_fit(LEFT, 222, ROOM, FACE_TEXT, 3, FOAM, v->notice);
		}
		else
		{
			if (install->state == INSTALL_UNKNOWN)
				snprintf(line, sizeof(line), "%s", state_words(install));
			else
				snprintf(line, sizeof(line), "%s %s, %s", mine->play, mine->version, state_words(install));
			text_fit(LEFT, 173, ROOM, FACE_TEXT, 3, AMBER, line);
			folder(194, install->folder, 2);
		}
	}
	text_fit(LEFT, 150, ROOM, FACE_NAME, 4, FOAM, mine->name);
	rule(352);
	y = 376;
	if (install->state == INSTALL_UNKNOWN && !v->outcome)
	{
		int length = snprintf(line, sizeof(line), "its code, to ask for it: ");

		for (i = 0; i < 8; i++)
			length += snprintf(line + length, sizeof(line) - length, "%02x", install->hash[i]);
		text_fit(LEFT, y, ROOM, FACE_QUIET, 2, QUIET, line);
	}
	else if (mine->newest[0])
	{
		snprintf(line, sizeof(line), "version %s is out, get it where u got proteus", mine->newest);
		text_fit(LEFT, y, ROOM, FACE_QUIET, 2, AMBER, line);
	}
	else if (v->outcome == WENT_WELL && install->state != INSTALL_READY)
		folder(y, install->folder, 1);
	else
		text_fit(LEFT, y, ROOM, FACE_QUIET, 2, QUIET, install->state == INSTALL_PACKED ? "your image stays as it is"
			: install->state != INSTALL_READY ? "your original is kept, you can switch back"
			: install->both ? install->on ? "on, with patches. BLACK on the list has em" : "off, n so are its patches"
			: install->on ? "on: your dashboard starts it" : "off: your dashboard starts the original");
	finish(list, mine->features || mine->nexts ? 4 : 3);
}

static int lines_of(int y, const char *title, const char (*lines)[RECOMP_LINE], int count, int high, uint32_t color)
{
	int i;

	if (!count)
		return y;
	text(LEFT, y, FACE_ACTION, AMBER, title);
	for (i = 0; i < count; i++)
		text_fit(LEFT, y + high + 3 + i * high, ROOM, FACE_TEXT, 3, color, lines[i]);
	return y + high + 3 + count * high + 8;
}

/* what the people who made it wrote about it in recomp.ini */
static void draw_features(void)
{
	static const button list[] = { { "B", "back" }, { "BACK", "exit" } };
	const recomp *mine = &v->list[v->installs[v->chosen].recomp];
	const proteus *shape = him(LION);
	int y, high = mine->features + mine->nexts > 8 ? 18 : 21;

	picture(shape, -5, 2, 0, 0);
	beard(shape);
	text_fit(LEFT, 150, ROOM, FACE_NAME, 4, FOAM, mine->play);
	y = lines_of(high == 18 ? 174 : 180, "in it", mine->feature, mine->features, high, FOAM);
	lines_of(y, "coming up", mine->next, mine->nexts, high, mix(FOAM, SHEET, 0.25f));
	finish(list, 2);
}

static void draw_working(void)
{
	static const button list[] = { { "B", "hold it to stop" } };
	const char *name = v->sheet ? v->sheet->custom.name : v->getting[0] ? v->getting : v->list[v->installs[v->chosen].recomp].name;
	const proteus *shape = him(v->unpacking ? screen_shape(v->percent) : BOAR);
	uint32_t ground = proteus_ground(shape);
	float phase = (clock_now % 62832) * 0.002f, grip = v->grip;
	float dx = 1.5f * sinf(phase * 9), dy = 1.2f * sinf(phase * 7);
	int percent = v->percent < 0 ? 0 : v->percent > 100 ? 100 : v->percent;
	char line[16];

	picture(shape, 3, 2, dx, dy);
	beard(shape);
	hands(shape, grip, dx + 8, dy - 26);
	shape_point(46, 266);
	shape_point(190, 265);
	shape_point(336, 266);
	shape_point(337, 297);
	shape_point(180, 298);
	shape_point(47, 297);
	shape_fill(INSET);
	rectangle(50, 270, 50 + 283 * percent / 100, 293, ground);
	text_fit(LEFT, 150, ROOM, FACE_NAME, 4, FOAM, name);
	snprintf(line, sizeof(line), "%d%%", percent);
	text(LEFT, 252, FACE_NUMBER, ground, line);
	text_right(336, 252, FACE_ACTION, FOAM, v->getting[0] ? v->resting < 0 ? "working on it" : "getting it" : v->unpacking ? "unpacking" : "setting up");
	text_fit(LEFT, 322, ROOM, FACE_TEXT, 3, FOAM, v->what);
	if (v->unpacking)
		text_fit(LEFT, 352, ROOM, FACE_QUIET, 2, QUIET, "this takes some minutes, but only once");
	finish(list, v->can_stop);
}

/* a code to type in somewhere else, in two halves when it is long */
static void big_code(int y, const char *code)
{
	int length = (int)strlen(code), half = length == 6 ? 3 : (int)strcspn(code, "-"), i;
	char line[16];

	snprintf(line, sizeof(line), "%.*s", half, code);
	code += half + (code[half] == '-');
	if (length <= 6)
	{
		i = (int)text(LEFT, y, FACE_CODE, INK, line);
		text(i + 20, y, FACE_CODE, INK, code);
		return;
	}
	i = (int)text(LEFT, y - 11, FACE_BIG, INK, line);
	text(i + 12, y - 11, FACE_BIG, INK, code);
}

static void waiting(int y)
{
	char line[40];

	snprintf(line, sizeof(line), "waiting for you%.*s", (int)(clock_now / 500 % 4), "...");
	text(LEFT, y, FACE_TEXT, FOAM, line);
}

static const char *discord_line(const here_seen *seen, char *line, int size)
{
	static const char *const shown[] = { "discord: %s", "hidden on discord: %s", "shows on discord: %s", "discord: %s" };

	switch (seen->discord)
	{
	case DISCORD_NONE: return "discord: not linked. X links it";
	case DISCORD_BUSY: return "discord: one sec";
	case DISCORD_LINKED:
		snprintf(line, size, shown[seen->shown], seen->discord_name);
		return line;
	default: return "";
	}
}

/* harbor.c does the work: he is held until he says whose Xbox it is */
static void draw_account(void)
{
	static const button stop[] = { { "B", "stop" } };
	static const button link_it[] = { { "A", "link it" }, { "B", "back" }, { "BACK", "exit" } };
	static const button again[] = { { "A", "link another" }, { "B", "back" }, { "BACK", "exit" } };
	static const button with_discord[][4] = { { { "X", "discord" }, { "A", "link another" }, { "B", "back" } },
		{ { "X", "hide it" }, { "A", "link another" }, { "B", "back" } }, { { "X", "show it" }, { "A", "link another" }, { "B", "back" } } };
	const harbor_state *link = &v->link.harbor;
	const here_seen *seen = &link->seen;
	int linked = link->step == HARBOR_IDLE && link->user[0];
	int code = link->step == HARBOR_CODE, discord = linked && seen->discord == DISCORD_CODE;
	const proteus *shape = him(code || discord ? SERPENT : link->step == HARBOR_BUSY ? LEOPARD
		: link->step == HARBOR_FAILED ? WATER : MAN);
	char line[120];
	int i, y;

	picture(shape, code || discord ? -5 : -4, code || discord ? 3 : 1, 0, 0);
	if (code || discord)
		slot(240, 304, proteus_ground(shape));
	beard(shape);
	if (linked && !discord)
		hands(shape, 1, 8, -26);
	text(LEFT, 150, FACE_NAME, FOAM, discord ? "discord" : "harbor");
	rule(352);
	if (code || discord)
	{
		text_fit(LEFT, 178, ROOM, FACE_TEXT, 3, FOAM, code || !seen->by_bot ? "on your phone or pc go to" : "on our discord server type");
		text_fit(LEFT, 202, ROOM, FACE_ACTION, 3, AMBER, code ? "xboxhomebrew.store/account" : seen->by_bot ? "/link" : "discord.com/activate");
		text_fit(LEFT, 226, ROOM, FACE_TEXT, 3, FOAM, discord && seen->by_bot ? "n put this in as the code:" : "sign in n type this in:");
		big_code(294, code ? link->code : seen->code);
		waiting(334);
		text_fit(LEFT, 376, ROOM, FACE_QUIET, 2, QUIET, code || seen->by_bot ? "the code is good for ten minutes" : "then discord shows when ur on here");
		finish(stop, 1);
		return;
	}
	if (link->step == HARBOR_BUSY)
	{
		text_fit(LEFT, 196, ROOM, FACE_BIG, 1, AMBER, "hold on");
		sentence(224, link->words);
		finish(stop, 1);
		return;
	}
	if (link->step == HARBOR_FAILED)
	{
		text_fit(LEFT, 196, ROOM, FACE_BIG, 1, AMBER, "he got away");
		sentence(224, link->words);
	}
	else if (linked && link->gone)
	{
		text_fit(LEFT, 196, ROOM, FACE_BIG, 1, AMBER, "not linked any more");
		text_fit(LEFT, 226, ROOM, FACE_TEXT, 3, FOAM, "the website took this xbox off.");
		text_fit(LEFT, 248, ROOM, FACE_TEXT, 3, FOAM, "A links it again");
	}
	else if (linked)
	{
		text_fit(LEFT, 186, ROOM, FACE_NAME, 4, AMBER, link->user);
		if (seen->discord == DISCORD_WRONG)
			sentence(216, seen->words);
		else
			text_fit(LEFT, 212, ROOM, FACE_TEXT, 3, FOAM, discord_line(seen, line, sizeof(line)));
		if (seen->discord == DISCORD_WRONG)
			;
		else if (seen->on)
		{
			snprintf(line, sizeof(line), seen->on == 1 ? "1 friend is on" : "%d friends r on", seen->on);
			text_fit(LEFT, 242, ROOM, FACE_ACTION, 2, AMBER, line);
			for (i = 0, y = 264; i < HERE_FRIENDS && i < seen->on && y < (seen->event[0] ? 320 : 332); i++, y += 21)
			{
				const here_friend *one = &seen->friends[i];

				snprintf(line, sizeof(line), "%s: %s%s%s", one->name, one->game, one->open ? ", u can join" : one->text[0] ? ", " : "", one->open ? "" : one->text);
				text_fit(LEFT, y, ROOM, FACE_TEXT, 3, FOAM, line);
			}
		}
		else
		{
			text_fit(LEFT, 250, ROOM, FACE_TEXT, 3, FOAM, "your friends, records n maps are on");
			text_fit(LEFT, 272, ROOM, FACE_TEXT, 3, FOAM, "harbor.xboxhomebrew.store");
			if (seen->unread)
			{
				snprintf(line, sizeof(line), seen->unread == 1 ? "1 new message there" : "%d new messages there", seen->unread);
				text_fit(LEFT, 302, ROOM, FACE_TEXT, 3, AMBER, line);
			}
		}
		if (seen->event[0])
		{
			if (seen->event_minutes)
				snprintf(line, sizeof(line), "in %d min: %s", seen->event_minutes, seen->event);
			else
				snprintf(line, sizeof(line), "on now: %s", seen->event);
			text_fit(LEFT, 340, ROOM, FACE_QUIET, 2, AMBER, line);
		}
	}
	else
	{
		text_fit(LEFT, 196, ROOM, FACE_BIG, 1, AMBER, "not linked yet");
		text_fit(LEFT, 226, ROOM, FACE_TEXT, 3, FOAM, "link this xbox, then your friends,");
		text_fit(LEFT, 248, ROOM, FACE_TEXT, 3, FOAM, "records n maps are under your name.");
		text_fit(LEFT, 270, ROOM, FACE_TEXT, 3, FOAM, "once, for every game that has it");
	}
	if (link->user[0] && !linked)
		snprintf(line, sizeof(line), "still linked to %s", link->user);
	else if (linked)
		snprintf(line, sizeof(line), "key %s%s%s", link->key, link->name[0] ? ", " : ". unlink it on the website", link->name);
	else
		snprintf(line, sizeof(line), "it works fine without one too");
	text_fit(LEFT, 376, ROOM, FACE_QUIET, 2, QUIET, line);
	if (linked && !link->gone && (seen->discord == DISCORD_NONE || seen->discord == DISCORD_WRONG || (seen->discord == DISCORD_LINKED && seen->shown != SHOWN_CANNOT)))
		finish(with_discord[seen->discord != DISCORD_LINKED ? 0 : seen->shown == SHOWN_YES ? 1 : 2], 3);
	else
		finish(link->user[0] ? again : link_it, 3);
}

/* ---------- patches from other people */

static void draw_no_patches(void)
{
	static const button list[] = { { "B", "back" }, { "BLACK", "get em" }, { "X", "search" } };
	const proteus *shape = him(TREE);
	char line[80];

	picture(shape, -4, 3, 0, 0);
	beard(shape);
	if (v->outcome == WENT_WRONG)
	{
		text(LEFT, 176, FACE_BIG, AMBER, "he got away");
		sentence(206, v->notice);
	}
	else if (v->patches)
	{
		text(LEFT, 176, FACE_BIG, AMBER, "no games for em");
		snprintf(line, sizeof(line), "%d patch%s in here, but none is for a game on this xbox", v->patches, v->patches == 1 ? "" : "es");
		sentence(206, line);
	}
	else
	{
		text(LEFT, 176, FACE_BIG, AMBER, "no patches yet");
		text_fit(LEFT, 206, ROOM, FACE_TEXT, 3, FOAM, "720p, widescreen n other stuff people");
		text_fit(LEFT, 228, ROOM, FACE_TEXT, 3, FOAM, "made for ur games. BLACK gets jays");
		text_fit(LEFT, 250, ROOM, FACE_TEXT, 3, FOAM, "whole collection, cable in. or do it");
		text_fit(LEFT, 272, ROOM, FACE_TEXT, 3, FOAM, "urself: put the zip from");
		text_fit(LEFT, 294, ROOM, FACE_TEXT, 3, AMBER, "github.com/JayYardley/");
		text_fit(LEFT, 314, ROOM, FACE_TEXT, 3, AMBER, "Xbox-Magic-Patches-by-Jay");
		text_fit(LEFT, 336, ROOM, FACE_TEXT, 3, FOAM, "in the patches folder, dont unpack it");
	}
	finish(list, 3);
}

/* rows of a list with a slot that goes along: one is called for each, twice */
static void draw_rows(int count, int id, const proteus *shape, void (*one)(int row, int y, uint32_t color, uint32_t mark))
{
	static int first;
	float at;
	int pass, i;

	first = v->row < first ? v->row : v->row >= first + ROWS ? v->row - ROWS + 1 : first;
	first = first + ROWS > count ? (count > ROWS ? count - ROWS : 0) : first;
	at = glide(ROW_TOP + (v->row - first) * ROW_HIGH, id);
	slot(at, at + ROW_HIGH + 2, proteus_ground(shape));
	beard(shape);
	for (pass = 0; pass < 2; pass++)
	{
		if (pass)
			text_rows((int)(at + 0.5f), (int)(at + 0.5f) + ROW_HIGH + 2);
		for (i = first; i < count && i < first + ROWS; i++)
			one(i, ROW_TOP + (i - first) * ROW_HIGH + 20, pass ? INK : FOAM, pass ? INK : AMBER);
	}
	text_rows(0, HEIGHT);
}

static void patch_game_row(int row, int y, uint32_t color, uint32_t mark)
{
	const patch_game *one = &v->patch_game[row];

	text_fit(LEFT, y, ROOM - (one->on ? 72 : 0), FACE_ROW, 4, color, one->name);
	if (one->on)
		text_right(MENU, y, FACE_STATE, mark, "patched");
}

static void draw_patch_list(void)
{
	static const button list[] = { { "A", "open" }, { "B", "back" }, { "BLACK", "get jays" }, { "X", "search" } };
	const proteus *shape = him(SERPENT);
	char line[80];

	if (!v->patch_games)
	{
		draw_no_patches();
		return;
	}
	picture(shape, -5, 2, 0, 0);
	draw_rows(v->patch_games, PATCH_LIST, shape, patch_game_row);
	rule(340);
	snprintf(line, sizeof(line), "%d of %d. hold L or R to go fast", v->row + 1, v->patch_games);
	text_fit(LEFT, 364, ROOM, FACE_TEXT, 3, v->outcome ? AMBER : FOAM, v->outcome ? v->notice : line);
	folder(387, v->patch_game[v->row].folder, 1);
	finish(list, 4);
}

static void patch_row_draw(int row, int y, uint32_t color, uint32_t mark)
{
	const patch_row *one = &v->sheet->row[row];
	int part = one->parent >= 0, dead = one->out || (part && !v->sheet->row[one->parent].on);
	const char *state = one->out ? "no" : one->on && !dead ? "on" : "off";

	if (color != INK && dead)
		color = mix(FOAM, SHEET, 0.45f);
	text_fit(LEFT + part * 18, y, ROOM - 34 - part * 18, part ? FACE_TEXT : FACE_ROW, 3, color, one->label);
	text_right(MENU, y, FACE_STATE, color == INK || !(one->on && !dead) ? color : mark, state);
}

static void draw_patches(void)
{
	static const button list[] = { { "A", "on/off" }, { "B", "back" }, { "START", "play" }, { "X", "put em in" } };
	static const button more[] = { { "A", "on/off" }, { "B", "back" }, { "BLACK", "get file" }, { "X", "put em in" } };
	const patch_sheet *sheet = v->sheet;
	const patch_row *one = &sheet->row[v->row];
	const proteus *shape = him(v->outcome == WENT_WELL ? MAN : LION);
	const char *warning;
	char line[180];

	picture(shape, -5, 2, 0, 0);
	if (!sheet->rows)
	{
		beard(shape);
		text_fit(LEFT, 150, ROOM, FACE_NAME, 4, FOAM, sheet->custom.name);
		text_fit(LEFT, 196, ROOM, FACE_BIG, 1, AMBER, "none that fit");
		if (sheet->other)
			sentence(226, "theyre for another version of the game, or another file of it");
		else
			sentence(226, "what there is for it cant go in safely, so proteus leaves it out");
		snprintf(line, sizeof(line), "urs is version %08X", (unsigned)sheet->crc);
		text_fit(LEFT, 286, ROOM, FACE_QUIET, 3, QUIET, line);
		finish(list + 1, 2);
		return;
	}
	draw_rows(sheet->rows, PATCHES, shape, patch_row_draw);
	rule(340);
	if (v->outcome)
		sentence(362, v->notice);
	else if (one->out)
	{
		text_fit(LEFT, 362, ROOM, FACE_TEXT, 3, FOAM, one->about);
		text_fit(LEFT, 384, ROOM, FACE_TEXT, 3, AMBER, sheet->mine);
	}
	else
	{
		text_fit(LEFT, 362, ROOM, FACE_TEXT, 3, FOAM, one->about[0] ? one->about : sheet->custom.name);
		warning = one->link[0] ? "needs a file, black gets it" : one->more ? "needs more files, see its page" : one->partly ? "only some of it fits" : one->heavy && !v->big_memory ? "can need 128 MB ram" : "";
		if (sheet->changed)
			snprintf(line, sizeof(line), "not in yet%s%s", warning[0] ? ". " : "", warning);
		else
			snprintf(line, sizeof(line), "%s%s%s%s", one->author[0] ? "by " : "", one->author,
				one->author[0] && warning[0] ? ". " : "", warning);
		text_fit(LEFT, 384, ROOM, FACE_QUIET, 2, sheet->changed || warning[0] ? AMBER : QUIET, line);
	}
	if (one->out)
		finish(list + 1, sheet->changed ? 3 : 2);
	else
		finish(one->link[0] ? more : list, sheet->changed ? 4 : 3);
}

/* ---------- a file for a patch: which one of a .zip, and where it goes */

static void pick_row(int row, int y, uint32_t color, uint32_t mark)
{
	const char *name = row ? v->got->file[row - 1].name : "all of it", *end = strrchr(name, '\\');
	char size[24];

	if (row)
	{
		snprintf(size, sizeof(size), "%u KB", (unsigned)(v->got->file[row - 1].size / 1024 + 1));
		text_right(MENU, y, FACE_STATE, mark, size);
	}
	text_fit(LEFT, y, ROOM - 80, FACE_ROW, 4, color, end ? end + 1 : name);
}

static void draw_pick(void)
{
	static const button list[] = { { "A", "this one" }, { "B", "cancel" } };
	const proteus *shape = him(LEOPARD);

	picture(shape, -4, 2, 0, 0);
	draw_rows(v->got->count + 1, PICK, shape, pick_row);
	rule(340);
	text_fit(LEFT, 364, ROOM, FACE_TEXT, 3, FOAM, "a zip. which one does it need?");
	if (v->row)
		folder(387, v->got->file[v->row - 1].name, 1);
	else
		text_fit(LEFT, 387, ROOM, FACE_QUIET, 3, QUIET, "without the pictures n readmes");
	finish(list, 2);
}

static void place_row(int row, int y, uint32_t color, uint32_t mark)
{
	int up = v->places->path[0] != 0;
	const place *one = &v->places->row[row - up];

	if (up && !row)
	{
		text(LEFT, y, FACE_ROW, color, "..");
		return;
	}
	if (color != INK && !one->folder)
		color = mix(FOAM, SHEET, 0.45f);
	text_fit(LEFT, y, ROOM - 60, FACE_ROW, 4, color, one->name);
	if (one->folder)
		text_right(MENU, y, FACE_STATE, mark, "folder");
}

static void draw_browse(void)
{
	static const button list[] = { { "A", "open" }, { "B", "cancel" }, { "X", "put it here" } };
	const proteus *shape = him(LEOPARD);
	const places *at = v->places;
	char line[GOT_NAME + 40];

	picture(shape, -4, 2, 0, 0);
	draw_rows(at->rows + (at->path[0] != 0), BROWSE, shape, place_row);
	rule(340);
	snprintf(line, sizeof(line), "%s goes in", v->getting);
	text_fit(LEFT, 364, ROOM, FACE_TEXT, 3, FOAM, line);
	if (at->path[0])
		folder(387, at->path, 1);
	else
		text_fit(LEFT, 387, ROOM, FACE_QUIET, 3, QUIET, at->inside ? "the game's main folder" : "pick a drive");
	finish(list, at->inside || at->path[0] ? 3 : 2);
}

/* something came in: nothing changes before somebody says so */
static void draw_news(void)
{
	static const button list[] = { { "A", "put it in" }, { "B", "later" } };
	const proteus *shape = him(LEOPARD);
	int i, y = 212, most = v->news_count > NEWS_NAMES ? NEWS_NAMES - 1 : v->news_count;
	char line[40];

	picture(shape, -4, 2, 0, 0);
	beard(shape);
	text(LEFT, 176, FACE_BIG, AMBER, "something new");
	for (i = 0; i < most; i++, y += 24)
		text_fit(LEFT, y, ROOM, FACE_ACTION, 4, FOAM, v->news_name[i]);
	if (most < v->news_count)
	{
		snprintf(line, sizeof(line), "n %d more", v->news_count - most);
		text(LEFT, y, FACE_TEXT, QUIET, line);
		y += 24;
	}
	y += 6;
	text_fit(LEFT, y, ROOM, FACE_TEXT, 3, FOAM, v->news == NEWS_ITSELF ? "put it in now? he starts again" : "put it in your game now? your saves");
	text_fit(LEFT, y + 22, ROOM, FACE_TEXT, 3, FOAM, v->news == NEWS_ITSELF ? "w the new one, takes a moment" : "n the original stay how they are");
	rule(352);
	text_fit(LEFT, 376, ROOM, FACE_QUIET, 2, QUIET, "later: it asks again the next time");
	finish(list, 2);
}

/* everything out of every game for a while, and in again */
static void draw_stock(void)
{
	static const button take[] = { { "A", "take em out" }, { "B", "back" } };
	static const button put[] = { { "A", "put em back" }, { "B", "back" } };
	static const button both[] = { { "A", "put em back" }, { "X", "take em out" }, { "B", "back" } };
	const proteus *shape = him(v->outcome == WENT_WRONG ? TREE : WATER);
	char line[80];

	picture(shape, -4, 2, 0, 0);
	beard(shape);
	text(LEFT, 176, FACE_BIG, AMBER, v->outcome ? v->title : v->resting ? "all stock now" : "back to stock");
	if (v->outcome)
		sentence(206, v->notice);
	else if (v->resting)
	{
		snprintf(line, sizeof(line), "%d game%s had stuff in, its on a list. put it all back in now?", v->resting, v->resting == 1 ? "" : "s");
		sentence(206, line);
	}
	else
	{
		text_fit(LEFT, 206, ROOM, FACE_TEXT, 3, FOAM, "takes every patch n custom version");
		text_fit(LEFT, 228, ROOM, FACE_TEXT, 3, FOAM, "out for now. ur games are byte for");
		text_fit(LEFT, 250, ROOM, FACE_TEXT, 3, FOAM, "byte what they were.");
		text_fit(LEFT, 278, ROOM, FACE_TEXT, 3, AMBER, "do it before u run xcat, so it only");
		text_fit(LEFT, 300, ROOM, FACE_TEXT, 3, AMBER, "gets the real ones. after that START");
		text_fit(LEFT, 322, ROOM, FACE_TEXT, 3, AMBER, "again puts it all back in");
	}
	if (!v->resting)
		finish(take, 2);
	else
		finish(v->outcome == WENT_WRONG ? both : put, v->outcome == WENT_WRONG ? 3 : 2);
}

/* ---------- the store */

/* words on as many lines as it takes: most of them from line skip on are drawn. How many there are */
static int paragraph(int y, int most, int skip, uint32_t color, const char *words)
{
	char line[100];
	int count = 0, size, end, i;

	while (*(words += strspn(words, " ")))
	{
		size = (int)strlen(words);
		size = size > (int)sizeof(line) - 1 ? (int)sizeof(line) - 1 : size;
		for (end = 0, i = 1; i <= size; i++)
			if (!words[i] || words[i] == ' ')
			{
				snprintf(line, sizeof(line), "%.*s", i, words);
				if (text_width(FACE_TEXT, line) > ROOM)
					break;
				end = i;
			}
		/* (one word that is longer than a line, like a link) */
		for (; !end && size > 1; size--)
		{
			snprintf(line, sizeof(line), "%.*s", size, words);
			if (text_width(FACE_TEXT, line) <= ROOM)
				end = size;
		}
		end = end ? end : 1;
		snprintf(line, sizeof(line), "%.*s", end, words);
		if (count >= skip && count < skip + most)
			text(LEFT, y + (count - skip) * 21, FACE_TEXT, color, line);
		words += end;
		count++;
	}
	return count;
}

static const char *store_kind(void)
{
	return v->store_kind == -1 ? "everything" : v->store_kind == -2 ? "on this xbox" : v->store->kind[v->store_kind];
}

static void store_row(int row, int y, uint32_t color, uint32_t mark)
{
	const shop_app *one = &v->store->list[v->store->shown[row]];

	text_fit(LEFT, y, ROOM - (one->here == SHOP_OLD ? 74 : one->here ? 30 : 0), FACE_ROW, 4, color, one->name);
	if (one->here)
		text_right(MENU, y, FACE_STATE, mark, one->here == SHOP_OLD ? "new one" : "in");
}

static void draw_store(void)
{
	static const button list[] = { { "A", "open" }, { "B", "back" }, { "X", "other kind" } };
	const proteus *shape = him(WATER);
	const shop_app *one;
	char line[100];

	picture(shape, -4, 2, 0, 0);
	if (!v->store || !v->store->shown_count)
	{
		beard(shape);
		text(LEFT, 176, FACE_BIG, AMBER, v->store ? "nothing here" : "no store right now");
		sentence(206, v->store ? "u got nothing from the store yet" : v->notice);
		finish(list + 1, v->store ? 2 : 1);
		return;
	}
	draw_rows(v->store->shown_count, STORE, shape, store_row);
	one = &v->store->list[v->store->shown[v->row < v->store->shown_count ? v->row : 0]];
	rule(340);
	snprintf(line, sizeof(line), "by %s", one->maker[0] ? one->maker : "somebody");
	text_fit(LEFT, 364, ROOM, FACE_TEXT, 3, v->outcome ? AMBER : FOAM, v->outcome ? v->notice : line);
	snprintf(line, sizeof(line), "%s, %d of %d. left n right: letters", store_kind(), v->row + 1, v->store->shown_count);
	text_fit(LEFT, 387, ROOM, FACE_QUIET, 2, QUIET, line);
	finish(list, 3);
}

static void draw_store_app(void)
{
	static const button get[] = { { "A", "get it" }, { "B", "back" }, { "X", "other drive" } };
	static const button have[] = { { "A", "start it" }, { "B", "back" }, { "X", "get the new one" } };
	static const button no[] = { { "B", "back" } };
	enum { LINES = 5 };
	const shop_app *app = &v->store->list[v->store_app];
	const shop_version *one = v->store_one;
	const proteus *shape = him(v->outcome == WENT_WELL ? MAN : v->outcome == WENT_WRONG ? WATER : LEOPARD);
	char line[200];
	int lines, size = (int)(one->size >> 20);

	picture(shape, -4, 2, 0, 0);
	beard(shape);
	if (v->outcome == WENT_WELL)
		hands(shape, 1, 8, -26);
	text_fit(LEFT, 150, ROOM, FACE_NAME, 4, FOAM, app->name);
	if (size)
		snprintf(line, sizeof(line), "%s, %d MB, by %s", one->version, size, app->maker);
	else
		snprintf(line, sizeof(line), "%s, %d KB, by %s", one->version, (int)(one->size >> 10) + 1, app->maker);
	text_fit(LEFT, 174, ROOM, FACE_TEXT, 3, AMBER, line);
	lines = paragraph(202, one->needs[0] ? LINES : LINES + 1, v->store_skip, FOAM, app->words);
	if (one->needs[0])
	{
		snprintf(line, sizeof(line), "needs ur own %s", one->needs);
		text_fit(LEFT, 312, ROOM, FACE_QUIET, 2, AMBER, line);
	}
	if (lines > LINES + !one->needs[0])
	{
		snprintf(line, sizeof(line), v->store_skip + LINES + !one->needs[0] >= lines ? "up: read it again" : "down: read on");
		text_right(MENU, 332, FACE_QUIET, QUIET, line);
	}
	rule(340);
	if (v->outcome)
		sentence(362, v->notice);
	else if (one->refuse[0])
		sentence(362, one->refuse);
	else if (v->store_folder[0])
	{
		text_fit(LEFT, 362, ROOM, FACE_TEXT, 3, app->here == SHOP_OLD ? AMBER : FOAM, app->here == SHOP_OLD ? "its here, but this one is newer" : "its on here");
		folder(384, v->store_folder, 1);
	}
	else
	{
		snprintf(line, sizeof(line), "goes on %s", v->store_drive);
		text_fit(LEFT, 362, ROOM, FACE_TEXT, 3, FOAM, line);
		text_fit(LEFT, 384, ROOM, FACE_QUIET, 2, QUIET, "any dashboard finds it there");
	}
	if (v->store_folder[0])
		finish(have, one->refuse[0] || app->here != SHOP_OLD ? 2 : 3);
	else if (one->refuse[0])
		finish(no, 1);
	else
		finish(get, 3);
}

void screen_draw(const view *what, uint32_t now)
{
	static int made;

	if (!made)
		wordmark_make("nomad", 0.44f);
	made = 1;
	v = what;
	clock_now = now;
	switch (v->screen)
	{
	case LOOKING: draw_looking(); break;
	case GAMES:
		if (!v->found)
			draw_none();
		else if (v->found == 1)
			draw_home();
		else
			draw_list();
		break;
	case GAME: draw_game(); break;
	case WORKING: draw_working(); break;
	case ACCOUNT: draw_account(); break;
	case FEATURES: draw_features(); break;
	case PATCH_LIST: draw_patch_list(); break;
	case PATCHES: draw_patches(); break;
	case PICK: draw_pick(); break;
	case BROWSE: draw_browse(); break;
	case STOCK: draw_stock(); break;
	case NEWS: draw_news(); break;
	case STORE: draw_store(); break;
	case STORE_APP: draw_store_app(); break;
	}
}

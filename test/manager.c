/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

MANAGER.C and SKIN.C on a pc: manager FOLDER, that is empty */

#include "../src/manager.h"
#include "../src/skin.h"
#include "../src/pottery.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int tests, bad;
static void check(const char *what, int good)
{
	tests++;
	if (!good)
		bad++, printf("WRONG: %s (%s)\n", what, working.trouble);
}

static manager all;
static char base[200];

static const char *at(const char *rest)
{
	static char room[8][PATH_SIZE];
	static int which;
	char *to = room[which = (which + 1) % 8], *c;

	snprintf(to, PATH_SIZE, "%s%s%s", base, *rest ? "/" : "", rest);
	for (c = to; *c; c++)
		if (*c == '/')
			*c = SLASH[0];
	return to;
}

static void make(const char *path, uint32_t size, int seed)
{
	file out = file_create(at(path));
	uint32_t i;

	for (i = 0; i < size; i++)
	{
		uint8_t one = (uint8_t)(i * 7 + (i >> 8) + seed);

		file_write(out, &one, 1);
	}
	file_close(out);
}

static int same(const char *path, uint32_t size, int seed)
{
	file in = file_open(at(path));
	uint32_t i;
	int good = in && file_size(in) == size;

	for (i = 0; i < size && good; i++)
	{
		uint8_t one;

		good = file_read(in, &one, 1) && one == (uint8_t)(i * 7 + (i >> 8) + seed);
	}
	if (in)
		file_leave(in);
	return good;
}

static int go(const char *folder, const char *pick, int what, const char *to)
{
	if (!manager_open(&all, at(folder), pick) || !work_take(&all, what) || !work_ready(to))
		return 0;
	work_run();
	return working.good;
}

static int tree(const char *top)
{
	char path[200];
	int good = 1;

	snprintf(path, sizeof(path), "%s/one.bin", top), good &= same(path, 300000, 1);
	snprintf(path, sizeof(path), "%s/in/two", top), good &= same(path, 5, 2);
	snprintf(path, sizeof(path), "%s/in/.dot", top), good &= same(path, 0, 3);
	snprintf(path, sizeof(path), "%s/in/none", top), good &= what_is(at(path)) == 2;
	return good;
}

int main(int count, char **words)
{
	char wrong[100], text[600], folder[PATH_SIZE];
	const char *name;
	skin one;
	int i;

	if (count < 2)
		return 1;
	snprintf(base, sizeof(base), "%s", words[1]);
	folder_make(at("a")), folder_make(at("b")), folder_make(at("a/Game")), folder_make(at("a/Game/in")), folder_make(at("a/Game/in/none"));
	make("a/Game/one.bin", 300000, 1), make("a/Game/in/two", 5, 2), make("a/Game/in/.dot", 0, 3), make("a/zed", 10, 4), make("a/Alone", 20, 5);
	/* looking */
	check("open", manager_open(&all, at("a"), "zed") && all.count == 3);
	check("folders first, then a to z", !strcmp(all.list[0].name, "Game") && !strcmp(all.list[1].name, "Alone") && all.list[1].size == 20);
	check("the pick", all.row == 2);
	check("none there", !manager_open(&all, at("nope"), 0) && all.count == 3);
	manager_split(at("a/Game"), folder, &name);
	check("split", !strcmp(folder, at("a")) && !strcmp(name, "Game"));
	manager_split("F:", folder, &name);
	check("split a drive", !folder[0] && !strcmp(name, "F:"));
	manager_drives(&all, "CEF", "F:");
	check("drives", all.count == 3 && all.row == 2 && !work_take(&all, WORK_DELETE));
	/* names */
	check("names", !manager_name("a b.c") && manager_name("") && manager_name("..") && manager_name("a:b") && manager_name(" a") && manager_name("a ")
		&& !manager_name("123456789012345678901234567890123456789012") && manager_name("1234567890123456789012345678901234567890123"));
	/* copying */
	check("copy", go("a", "Game", WORK_COPY, at("b")) && tree("b/Game") && tree("a/Game"));
	check("counted", working.files == 6 && working.all_files == 6 && working.bytes == 300005 && working.all_bytes == 300005);
	check("not over it", !go("a", "Game", WORK_COPY, at("b")) && strstr(working.trouble, "already"));
	check("not into itself", !go("a", "Game", WORK_COPY, at("a/Game/in")) && tree("a/Game"));
	check("not in the same place", !go("a", "Game", WORK_COPY, at("a")));
	check("not where the drives are", !go("a", "Game", WORK_COPY, ""));
	/* (one that only begins the same is another one) */
	folder_make(at("a/Game2"));
	check("next to it", go("a", "Game", WORK_COPY, at("a/Game2")) && tree("a/Game2/Game"));
	/* stopping: nothing half stays, the old one does */
	manager_open(&all, at("a"), "Game"), work_take(&all, WORK_MOVE), folder_make(at("c"));
	snprintf(folder, sizeof(folder), "." SLASH "%s", at("c")), work_ready(folder);
	working.stop = 1;
	work_run();
	check("stopped", !working.good && working.done && !what_is(at("c/Game")) && tree("a/Game"));
	/* moving: on one drive, and to "another" */
	check("move", go("b", "Game", WORK_MOVE, at("c")) && tree("c/Game") && !what_is(at("b/Game")));
	snprintf(folder, sizeof(folder), "." SLASH "%s", at("b"));
	check("move far", go("c", "Game", WORK_MOVE, folder) && tree("b/Game") && !what_is(at("c/Game")));
	/* more than one, and deleting */
	manager_open(&all, at("a"), 0);
	for (i = 0; i < all.count; i++)
		if (strcmp(all.list[i].name, "zed"))
			all.list[i].marked = 1, all.marked++;
	check("take", work_take(&all, WORK_DELETE) == 3 && all.marked == 3 && work_ready(0));
	work_run();
	check("delete", working.good && !what_is(at("a/Game")) && !what_is(at("a/Alone")) && !what_is(at("a/Game2")) && same("a/zed", 10, 4) && tree("b/Game"));
	check("nothing left to do", !work_ready(at("b")));
	manager_open(&all, at("a"), "zed"), work_take(&all, WORK_COPY), file_delete(at("a/zed"));
	check("gone meanwhile", !work_ready(at("b")) && strstr(working.trouble, "any more"));
	/* skins */
	skin_plain(&one);
	strcpy(text, "\xEF\xBB\xBFname = my one\r\n# a remark\r\nglaze=#102030\n  clay = AABBCC  \nflip = yes\n\nborder.games = dots\npot.apps = cup\nwords.recent = the last ones");
	skin_read(&one, text, wrong, sizeof(wrong));
	check("skin", !wrong[0] && !strcmp(one.name, "my one") && one.glaze == 0x102030 && one.clay == 0xAABBCC && one.flip && one.borders[SHELF_KIND] == BORDER_DOTS
		&& one.pots[KIND_APP] == POT_CUP && !strcmp(one.words[SHELF_RECENT], "the last ones") && one.light == 0xF1E4CB);
	{
		static const char *const no[] = { "glaze = red", "glaze = 12345", "glaze", "glas = 102030", "flip = maybe", "border.x = dots", "border.games = x", "pot.recent = cup", "pot.games = mug", "words.games =", "= x" };

		for (i = 0; i < (int)(sizeof(no) / sizeof(no[0])); i++)
		{
			skin_plain(&one);
			snprintf(text, sizeof(text), "#\n%s\ninsk = 1\nink = 010203", no[i]);
			skin_read(&one, text, wrong, sizeof(wrong));
			check(no[i], !strncmp(wrong, "line 2,", 7) && one.ink == 0x010203);
		}
	}
	printf("%d tests, %d wrong\n", tests, bad);
	return bad != 0;
}

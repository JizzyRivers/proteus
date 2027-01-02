/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

LIBRARY.C: tests of src/library.c on a pc: ./library EMPTY_FOLDER. With a second folder, that has Games, Homebrew
and so on in it, it lists what is in there. */

#include "../src/about.h"
#include "../src/emulator.h"
#include "../src/library.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static library all, again;
static uint8_t gone[PROGRAMS];
static int bad, tests;

#define CHECK(what) do { tests++; if (!(what)) { bad++; printf("line %d: %s\n", __LINE__, #what); } } while (0)

static void name_is(const char *folder, const char *name)
{
	char got[PATH_SIZE];

	library_name(got, sizeof(got), folder);
	tests++;
	if (strcmp(got, name))
	{
		bad++;
		printf("%s: \"%s\" and not \"%s\"\n", folder, got, name);
	}
}

static void make(const char *root, const char *place, const char *name, int with_xbe)
{
	char path[PATH_SIZE * 2];
	file out;

	snprintf(path, sizeof(path), "%s/%s", root, place);
	folder_make(path);
	snprintf(path, sizeof(path), "%s/%s/%s", root, place, name);
	folder_make(path);
	strcat(path, with_xbe ? "/default.xbe" : "/readme.txt");
	out = file_create(path);
	file_write(out, "x", 1);
	file_close(out);
}

static int row_of(const library *in, const char *name)
{
	int i;

	for (i = 0; i < in->shown_count; i++)
		if (!strcmp(in->list[in->shown[i]].name, name))
			return i;
	return -1;
}

static int stop_at_once(int percent, const char *what) { (void)percent, (void)what; return 1; }

int main(int count, char **words)
{
	const char *root = words[1];
	char path[PATH_SIZE], marks[PATH_SIZE], many[40];
	int i, stopped = 0;
	file out;

	if (count > 2)
	{
		library_begin(&all);
		library_look(&all, words[2], 1, 0, &stopped);
		library_finish(&all);
		for (i = 0; i < all.count; i++)
			printf("%d|%s|%s\n", all.list[i].kind, all.list[i].name, all.list[i].folder);
		printf("%d programs, %u letters, full %d\n", all.count, all.used, all.full);
		return 0;
	}
	name_is("F:" SLASH "Games" SLASH "007 - Agent Under Fire (Usa)", "007 - Agent Under Fire");
	name_is("Some Game (Europe) (En,Fr,De)", "Some Game");
	name_is("Some Game (USA, Europe)", "Some Game");
	name_is("Some Game (Disc 2)", "Some Game (Disc 2)");
	name_is("Atari - 2600 (ReduX)", "Atari - 2600 (ReduX)");
	name_is("Xbox_Xbrew_Abusex", "Abusex");
	name_is("Xbox_Xbrew_Breakoutx3D", "Breakoutx3D");
	name_is("XBOX_XBOR_AlienVsPredator", "Alien Vs Predator");
	name_is("XBOX_XBOR_ATaleOfVengeance", "A Tale Of Vengeance");
	name_is("XBOX_XBOR_8Man", "8 Man");
	name_is("Aeon Flux (Usa-Jpn)", "Aeon Flux");
	name_is("Some Game (Unl)", "Some Game (Unl)");
	name_is("(Usa)", "(Usa)");
	name_is("PCSXbox", "PCSXbox");

	make(root, "Games", "Zebra (Usa)", 1);
	make(root, "Games", "apple", 1);
	make(root, "Games", "Not One", 0);
	make(root, "Homebrew", "Xbox_Xbrew_Moon", 1);
	make(root, "Emulators (ReduX)", "Mame", 1);
	make(root, "OpenBOR", "XBOX_XBOR_ArtOfFighting", 1);
	make(root, "Apps", "7 Tools", 1);
	make(root, "Other", "Hidden", 1);
	library_begin(&all);
	/* first every folder, and then without what cannot be started: the same as at once */
	library_look(&all, root, 0, 0, &stopped);
	library_finish(&all);
	CHECK(all.count == 7 && !stopped);
	for (i = 0; i < all.count; i++)
	{
		gone[i] = !library_check(&all, i);
		CHECK(gone[i] == !strcmp(all.list[i].name, "Not One"));
	}
	CHECK(library_drop(&all, gone) == 1 && all.count == 6);
	library_begin(&again);
	library_look(&again, root, 1, 0, &stopped);
	library_finish(&again);
	CHECK(again.count == 6 && !again.full && !stopped);
	for (i = 0; i < 6; i++)
		CHECK(!strcmp(all.list[i].folder, again.list[i].folder) && !strcmp(all.list[i].name, again.list[i].name) && all.list[i].kind == again.list[i].kind);
	library_show(&all, SHELF_ALL, "");
	CHECK(all.shown_count == 6 && row_of(&all, "7 Tools") == 0 && row_of(&all, "apple") == 1 && row_of(&all, "Zebra") == 5);
	library_show(&all, SHELF_KIND + KIND_GAME, "");
	CHECK(all.shown_count == 2 && row_of(&all, "Hidden") < 0 && row_of(&all, "Not One") < 0);
	library_show(&all, SHELF_ALL, "MA");
	CHECK(all.shown_count == 1 && row_of(&all, "Mame") == 0);
	library_show(&all, SHELF_ALL, "nothing like it");
	CHECK(all.shown_count == 0 && library_letter(&all, 0, 1) == 0);

	/* letters: 7 apple Art Mame Moon Zebra */
	library_show(&all, SHELF_ALL, "");
	CHECK(library_letter(&all, 0, 1) == 1 && library_letter(&all, 1, 1) == 3 && library_letter(&all, 5, 1) == 0);
	CHECK(library_letter(&all, 4, -1) == 1 && library_letter(&all, 0, -1) == 5 && library_letter(&all, 5, -1) == 3);

	snprintf(path, sizeof(path), "%s/library.txt", root);
	snprintf(marks, sizeof(marks), "%s/marks.txt", root);
	CHECK(!library_load(&again, path));
	CHECK(library_save(&all, path) && library_load(&again, path) && again.count == 6);
	for (i = 0; i < 6; i++)
		CHECK(!strcmp(all.list[i].folder, again.list[i].folder) && all.list[i].kind == again.list[i].kind);

	/* favourites, and the order of what was played */
	library_load_marks(&all, marks);
	all.list[5].favourite = 1;
	library_played(&all, 0);
	library_played(&all, 3);
	library_played(&all, 2);
	library_played(&all, 3);
	library_show(&all, SHELF_RECENT, "");
	CHECK(all.shown_count == 3 && all.shown[0] == 3 && all.shown[1] == 2 && all.shown[2] == 0);
	CHECK(library_save_marks(&all, marks));
	library_load_marks(&again, marks);
	library_show(&again, SHELF_RECENT, "");
	CHECK(again.shown_count == 3 && again.shown[0] == 3 && again.shown[1] == 2 && again.shown[2] == 0);
	library_show(&again, SHELF_FAVOURITES, "");
	CHECK(again.shown_count == 1 && again.shown[0] == 5);

	/* a list that was cut off, one of something else, and one with a wrong kind in it */
	out = file_create(path);
	file_write(out, "proteus library 1\n3\n0F:/a\n0F:/b\n0F:/", 36);
	file_close(out);
	CHECK(!library_load(&again, path) && again.count == 0);
	out = file_create(path);
	file_write(out, "hello\n", 6);
	file_close(out);
	CHECK(!library_load(&again, path));
	out = file_create(path);
	file_write(out, "proteus library 1\n1\n9F:/a\n", 26);
	file_close(out);
	CHECK(!library_load(&again, path));

	/* stopping, more played than it keeps, and more than fit */
	stopped = 0;
	library_begin(&all);
	library_look(&all, root, 1, stop_at_once, &stopped);
	CHECK(stopped && all.count < 6);
	library_begin(&all);
	out = file_create(path);
	snprintf(many, sizeof(many), "proteus library 1\n%d\n", PROGRAMS);
	file_write(out, many, (uint32_t)strlen(many));
	for (i = 0; i < PROGRAMS + 5; i++)
	{
		snprintf(many, sizeof(many), "0F:/Games/number %d\n", i);
		file_write(out, many, (uint32_t)strlen(many));
	}
	file_close(out);
	CHECK(library_load(&all, path) && all.full && all.count == PROGRAMS);
	for (i = 0; i < RECENT + 6; i++)
		library_played(&all, i);
	library_show(&all, SHELF_RECENT, "");
	CHECK(all.shown_count == RECENT && all.shown[0] == RECENT + 5 && all.shown[RECENT - 1] == 6);
	library_show(&all, SHELF_ALL, "");
	CHECK(all.shown_count == PROGRAMS);
	/* what a game says about itself */
	{
		static const char page[] = "<synopsis>\n<title>Tom &amp; Jerry</title>\n<developer>N/A</developer>\n"
			"<genre>Sports, Soccer</genre>\n<release_date>22 Apr 2002</release_date>\n<titleid>4541000B</titleid>\n"
			"<overview>One  two\n\tthree</overview></synopsis>";
		about it;

		about_read(&it, page);
		CHECK(!strcmp(it.title, "Tom & Jerry") && !it.maker[0] && !strcmp(it.genre, "Sports, Soccer"));
		CHECK(!strcmp(it.year, "2002") && it.title_id == 0x4541000B && !strcmp(it.words, "One two three"));
		CHECK(!strcmp(it.seller, "") || it.seller[0]);
		about_read(&it, "<publisher>A &amp; B</publisher><esrb>T</esrb><esrb_descriptors>Blood</esrb_descriptors><rating>8.3 / 10</rating><features_online/>"
			"<features_general>Players 1-4</features_general><release_date>N/A</release_date><year>2007</year><platform>Wii</platform>");
		CHECK(!strcmp(it.seller, "A & B") && !strcmp(it.age, "T") && !strcmp(it.age_why, "Blood") && it.rating == 83 && !it.online[0]);
		CHECK(!strcmp(it.features, "Players 1-4") && !strcmp(it.year, "2007") && !it.date[0] && !strcmp(it.platform, "Wii") && about_any(&it));
		about_read(&it, "<rating>10</rating>");
		CHECK(it.rating == 100);
		about_read(&it, "<rating>4/5</rating>");
		CHECK(it.rating == 80);
		about_read(&it, "<rating>83</rating>");
		CHECK(it.rating == 83);
		about_read(&it, "<rating>none</rating>");
		CHECK(!it.rating && !about_any(&it));
		about_read(&it, "<rating>nan</rating>");
		CHECK(!it.rating);
		about_read(&it, "<rating>-3 / 0</rating>");
		CHECK(!it.rating);
		about_read(&it, "<title>never ends");
		CHECK(!it.title[0] && !it.title_id);
		about_read(&it, "");
		CHECK(!it.title[0] && !it.words[0]);
	}
	/* inside an emulator */
	{
		static const char page[] = "Lode Runner\r\nPlatform: NES\r\nGenre: Arcade\r\nRelease Year: 1987\r\nDeveloper: Broderbund\r\n____________\r\n\r\nThe  player\r\nruns.\r\n";
		static uint8_t xbe[200000], data[LAUNCH_SIZE];
		static emulator it;
		static const char *const files[] = { "roms/Adventure (USA).zip", "roms/Pong.a26", "roms/readme.txt", "roms/(1) Licensed/Zoo.zip",
			"roms/Disc/Big One.cue", "roms/Disc/Big One (Track 1).bin", "Media/Artwork/Titles/Pong.png", "Media/Artwork/Box Front/Pong.png",
			"Media/Artwork/3D Boxart/Adventure (USA).jpg", "Media/Artwork/3D Boxart/Pong.txt" };
		static const char *const folders[] = { "", "/bios", "/sysroms", "/roms", "/roms/(1) Licensed", "/roms/Disc", "/Media", "/Media/Artwork",
			"/Media/Artwork/Titles", "/Media/Artwork/Box Front", "/Media/Artwork/3D Boxart" };
		char base[PATH_SIZE], game[PATH_SIZE], art[PATH_SIZE * 2];
		unsigned n;
		about about_it;

		about_read_synopsis(&about_it, page);
		CHECK(!strcmp(about_it.title, "Lode Runner") && !strcmp(about_it.genre, "Arcade") && !strcmp(about_it.year, "1987"));
		CHECK(!strcmp(about_it.maker, "Broderbund") && !strcmp(about_it.words, "The player runs."));
		about_read_synopsis(&about_it, "just some text\nGenre: no");
		CHECK(!about_it.title[0] && !about_it.genre[0]);
		about_read_synopsis(&about_it, "");
		CHECK(!about_it.title[0]);

		snprintf(base, sizeof(base), "%s" SLASH "Atari", root);
		for (n = 0; n < sizeof(folders) / sizeof(folders[0]); n++)
		{
			snprintf(path, sizeof(path), "%s%s", base, folders[n]);
			folder_make(path);
		}
		for (n = 0; n < sizeof(files) / sizeof(files[0]); n++)
		{
			snprintf(path, sizeof(path), "%s/%s", base, files[n]);
			out = file_create(path);
			file_write(out, "x", 1);
			file_close(out);
		}
		CHECK(emulator_open(&it, &all, base, 0) && all.count == 4 && !it.direct && it.kinds == 3);
		CHECK(!strcmp(it.kind[0], "3D Boxart") && !strcmp(it.kind[1], "Box Front") && !strcmp(it.kind[2], "Titles"));
		library_show(&all, SHELF_ALL, "");
		CHECK(row_of(&all, "Adventure (USA)") == 0 && row_of(&all, "Big One") == 1 && row_of(&all, "Pong") == 2 && row_of(&all, "Zoo") == 3);
		CHECK(!emulator_art(&it, 0, all.list[2].folder, art, sizeof(art)) && emulator_art(&it, 1, all.list[2].folder, art, sizeof(art)));
		CHECK(emulator_art(&it, 0, all.list[0].folder, art, sizeof(art)) && !strcmp(art + strlen(art) - 4, ".jpg"));
		CHECK(!emulator_open(&it, &all, base, stop_at_once));

		/* the number at every place around the edge of two pieces, at the very end, and cut off there */
		snprintf(path, sizeof(path), "%s/default.xbe", base);
		for (i = 65530; i < 65540 + 2; i++)
		{
			int at = i < 65540 ? i : i == 65540 ? (int)sizeof(xbe) - 4 : (int)sizeof(xbe) - 3;

			memset(xbe, 0x77, sizeof(xbe));
			for (n = 0; n < 4 && at + n < sizeof(xbe); n++)
				xbe[at + n] = (uint8_t)(LAUNCH_MAGIC >> n * 8);
			out = file_create(path);
			file_write(out, xbe, sizeof(xbe));
			file_close(out);
			CHECK(emulator_open(&it, &all, base, 0) && it.direct == (i != 65541));
		}
		snprintf(game, sizeof(game), "%s" SLASH "roms" SLASH "Pong.a26", base);
		CHECK(emulator_launch(&it, game, "\\Device\\Harddisk0\\Partition1\\Apps\\Pharos\\default.xbe", data));
		CHECK(data[0] == 0x77 && data[3] == 0xEE && !strcmp((char *)data + 4, "D:" SLASH "roms" SLASH "Pong.a26"));
		CHECK(!strcmp((char *)data + 304, "default.xbe") && !strcmp((char *)data + 404, "\\Device\\Harddisk0\\Partition1\\Apps\\Pharos"));
		CHECK(!emulator_launch(&it, "F:\\somewhere else.zip", "\\Device\\a\\default.xbe", data));
	}
	printf("%d tests, %d wrong\n", tests, bad);
	return bad != 0;
}

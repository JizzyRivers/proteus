/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

PREVIEW_PHAROS.C: pictures of the dashboard's screens on a pc.
  preview OUT DRIVES...     (w src/shop.c n src/unzip.c too) DRIVES: folders that have Games, Homebrew and so on in them. art.raw (200x283, 32 bits)
  and about.xml in OUT are used for the picked one, if they are there */

#include "draw.h"
#include "pharos.h"
#include "proteus.h"

#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static library all;
static uint32_t art[ART_WIDE * ART_HIGH];
static const char *folder;

static void shot(const pharos_view *v, const char *name)
{
	static const uint8_t header[54] = { 'B', 'M', [2] = 0x36, 0xC0, 0x12, [10] = 54, [14] = 40,
		[18] = WIDTH & 255, WIDTH >> 8, [22] = HEIGHT & 255, HEIGHT >> 8, [26] = 1, [28] = 32 };
	char path[300];
	clock_t start = clock();
	FILE *out;
	int i;

	for (i = 0; i < 50; i++)
		pharos_draw(v, 5000 + i * 40);
	printf("%-10s %.3f ms\n", name, (clock() - start) * 20.0 / CLOCKS_PER_SEC);
	snprintf(path, sizeof(path), "%s/%s.bmp", folder, name);
	if (!(out = fopen(path, "wb")))
		return;
	fwrite(header, 1, 54, out);
	for (i = HEIGHT - 1; i >= 0; i--)
		fwrite(canvas[i], 4, WIDTH, out);
	fclose(out);
}

/* the picture other dashboards show for it: tools/icon.py makes default.tbn from this */
static void icon(void)
{
	static const uint8_t header[54] = { 'B', 'M', [2] = 0x36, 0, 0x04, [10] = 54, [14] = 40,
		[18] = 0, 1, [22] = 0, 1, [26] = 1, [28] = 32 };
	char path[300];
	FILE *out;
	int y;

	rectangle(0, 0, WIDTH, HEIGHT, INSET);
	emblem_pharos(0, 0, 1, 0.6f);
	snprintf(path, sizeof(path), "%s/icon.bmp", folder);
	if (!(out = fopen(path, "wb")))
		return;
	fwrite(header, 1, 54, out);
	for (y = 255; y >= 0; y--)
		fwrite(canvas[y], 4, 256, out);
	fclose(out);
}

static int png_sprite(const char *path, sprite *out, char *why, int size)
{
	png_image png = { .version = PNG_IMAGE_VERSION };

	if (!png_image_begin_read_from_file(&png, path))
	{
		snprintf(why, size, "%s", png.message);
		return 0;
	}
	png.format = PNG_FORMAT_BGRA;
	out->wide = png.width, out->high = png.height;
	out->pixels = malloc(PNG_IMAGE_SIZE(png));
	if (out->pixels && png_image_finish_read(&png, 0, out->pixels, 0, 0))
		return 1;
	snprintf(why, size, "%s", png.message);
	free(out->pixels);
	return 0;
}

static void some_facts(const program *one, int *year, int *rating)
{
	*year = one->name[0] & 1 ? 2000 + one->name[1] % 7 : 0, *rating = one->name[0] % 3 ? 60 + one->name[1] % 41 : 0;
}

int main(int count, char **words)
{
	static char page[16384];
	pharos_view v = { .all = &all, .version = "0.4", .shelves = SHELVES, .what = "" };
	char path[300];
	int i, stopped = 0;
	FILE *in;

	if (count > 3 && !strcmp(words[1], "-skin"))
	{
		char wrong[120];

		if (!skin_load(words[2], png_sprite, wrong, sizeof(wrong)))
			printf("there is no skin.txt in %s\n", words[2]);
		else if (wrong[0])
			printf("%s\n", wrong);
		words += 2, count -= 2;
	}
	else
		skin_plain(&dress);
	pharos_dress();
	if (count < 3)
	{
		printf("preview [-skin FOLDER] OUT DRIVE...\n");
		return 1;
	}
	folder = words[1];
	strcpy(v.clock, "21:45");
	icon();
	library_begin(&all);
	for (i = 2; i < count; i++)
		library_look(&all, words[i], 1, 0, &stopped);
	library_finish(&all);
	snprintf(path, sizeof(path), "%s/art.raw", folder);
	if ((in = fopen(path, "rb")))
	{
		if (fread(art, 4, ART_WIDE * ART_HIGH, in) == ART_WIDE * ART_HIGH)
			v.art = art, v.art_wide = ART_WIDE, v.art_high = ART_HIGH;
		fclose(in);
	}
	snprintf(path, sizeof(path), "%s/about.xml", folder);
	if ((in = fopen(path, "rb")))
	{
		page[fread(page, 1, sizeof(page) - 1, in)] = 0;
		about_read(&v.it, page);
		fclose(in);
	}
	v.ready = 1;
	for (i = 0; i < all.count; i += 97)
		all.list[i].favourite = 1;
	v.shelf = SHELF_KIND;
	library_show(&all, v.shelf, "");
	shot(&v, "games");
	for (i = 0; i < KINDS; i++)
	{
		char name[8];

		v.shelf = SHELF_KIND + i, v.row = 0;
		library_show(&all, v.shelf, "");
		snprintf(name, sizeof(name), "kind%d", i);
		stopped = v.art_wide, v.art_wide = 0;
		shot(&v, name);
		v.art_wide = stopped;
	}
	v.shelf = SHELF_KIND;
	library_show(&all, v.shelf, "");
	v.row = all.shown_count / 2;
	v.art_wide = 0;
	memset(&v.it, 0, sizeof(v.it));
	shot(&v, "noart");
	v.shelf = SHELF_ALL, v.row = 1, v.typing = 1, v.key = 12;
	strcpy(v.search, "street");
	library_show(&all, v.shelf, v.search);
	shot(&v, "search");
	v.shelf = SHELF_RECENT, v.typing = v.row = 0, v.search[0] = 0;
	library_show(&all, v.shelf, "");
	shot(&v, "recent");
	v.inside = "Nintendo - Super Nintendo (ReduX)", v.shelves = SHELF_KIND, v.shelf = SHELF_ALL;
	library_show(&all, v.shelf, "");
	shot(&v, "inside");
	strcpy(v.it.words, "The player controls a stick figure, collecting all the gold in the level, and avoiding robots trying to catch the player. "
		"The levels feature a multi-story brick platform motif, with ladders and hand-to-hand bars suspended in the air offering multiple "
		"ways to travel within the level. The player can dig holes into the brick floors and temporarily trap the robots.");
	v.gallery = v.reading = v.pages = 1, v.caption = "about";
	shot(&v, "reading");
	v.gallery = 0, v.inside = 0;
	/* a game with all there can be: about.xml, art.raw n back.raw (80x60) */
	snprintf(path, sizeof(path), "%s/back.raw", folder);
	if ((in = fopen(path, "rb")))
	{
		static uint32_t small[BACK_WIDE * BACK_HIGH], wall[WIDTH * HEIGHT];
		static char xml[16384];
		int all_there = fread(small, 4, BACK_WIDE * BACK_HIGH, in) == BACK_WIDE * BACK_HIGH;

		fclose(in);
		snprintf(path, sizeof(path), "%s/about.xml", folder);
		if (all_there && (in = fopen(path, "rb")))
		{
			xml[fread(xml, 1, sizeof(xml) - 1, in)] = 0;
			fclose(in);
			about_read(&v.it, xml);
			pharos_wall(small, wall);
			v.art_wide = ART_WIDE, v.art_high = ART_HIGH;
			v.shelves = SHELVES, v.shelf = SHELF_KIND, v.fact = some_facts;
			library_show(&all, v.shelf, "");
			v.row = 5;
			shot(&v, "rated");
			v.wall = wall;
			shot(&v, "wall");
			v.gallery = 1, v.pages = 9, v.reading = READ_STORY;
			shot(&v, "wall_story");
			v.skip = 99;
			shot(&v, "wall_story_end");
			v.reading = READ_FACTS, v.caption = "all about it";
			shot(&v, "wall_facts");
			v.wall = 0;
			shot(&v, "facts");
			v.gallery = v.skip = 0, v.fact = 0;
		}
	}
	v.looking = v.can_stop = 1, v.found = 812, v.what = "G:\\Games";
	shot(&v, "looking");
	v.looking = 0;
	v.gallery = 1, v.reading = 0, v.pages = 5, v.page = 2, v.caption = "screenshot", v.shelf = SHELF_ALL, v.search[0] = 0;
	{
		static uint32_t big[480 * 330];

		for (i = 0; i < 480 * 330; i++)
			big[i] = mix(0x204060, 0xC0D0A0, (float)(i / 480) / 330);
		library_show(&all, v.shelf, "");
		v.big = big, v.big_wide = 480, v.big_high = 330;
		shot(&v, "gallery");
	}
	v.gallery = 0;
	strcpy(v.address, "192.168.1.50");
	v.login = "user n password: xbox";
	v.ftp = v.ftp_busy = 1, v.ftp_people = 3, v.ftp_speed = 9216 + 300;
	strcpy(v.ftp_last, "a long name of some game on it.iso");
	v.cpu = 48, v.board = 39, v.memory = 41, v.drives = 4;
	v.drive[0].letter = 'C', v.drive[0].all = 500, v.drive[0].free = 100;
	v.drive[1].letter = 'E', v.drive[1].all = 4880, v.drive[1].free = 2100;
	v.drive[2].letter = 'F', v.drive[2].all = 1900000, v.drive[2].free = 700000;
	v.drive[3].letter = 'G', v.drive[3].all = 1900000, v.drive[3].free = 31000;
	{
		static const pharos_row rows[] = { { "skin", "clay", "left n right change it" }, { "ftp server", "on", 0 }, { "drive C", "locked", "locked: nothing can change the system by accident" },
			{ "screen saver", "5 min", 0 }, { "fan", "auto", 0 }, { "front light", "auto", 0 }, { "clock from the internet", "on", 0 }, { "time zone", "+1:00", 0 },
			{ "ftp password", "xbox", 0 }, { "back up the eeprom", 0, 0 }, { "clear the caches", 0, 0 } };
		static manager some;
		static work w = { .what = WORK_COPY, .running = 1, .files = 120, .all_files = 418, .bytes = 1700000000, .all_bytes = 4100000000u, .name = "textures_level_2.dat" };

		v.menu = rows, v.menu_rows = 11, v.menu_row = 2, v.menu_title = "settings";
		shot(&v, "menu");
		{
			static const pharos_row back[] = { { "look for new things", 0, "goes over all the drives again" }, { "files", 0, "copy, move, delete, rename" }, { "settings", 0, "skins, ftp, fan, light, clock" },
				{ "harbor", "ALongNameOf20Letters", "friends, records n game nights" }, { "u pick one", 0, "goes to any game on this shelf" }, { "start the disc", 0, 0 }, { "restart the xbox", 0, 0 }, { "turn it off", 0, 0 } };

			v.menu = back, v.menu_rows = 8, v.menu_row = 3, v.menu_title = "back room";
			shot(&v, "back_room");
		}
		{
			static const pharos_row harbor[] = { { "this xbox", "ALongNameOf20Letters", "TL6J, Living room. A links it again" }, { "discord", "somebody.with.a.long_name", "unlink it on xboxhomebrew.store/account" },
				{ "show it on discord", "on", "what ur playin, for who sees ur profile" }, { "bob", "TimeSplitters DX", "has a room open, u can join. Co-op" }, { "WWWWWWWWWWWWWWWWWWWW", "Proteus Pharos", "is on right now" },
				{ "game night", "soon", "friday fight night, Halo DX" }, { "new messages", "3", "read em on harbor.xboxhomebrew.store" } };

			v.menu = harbor, v.menu_rows = 7, v.menu_row = 3, v.menu_title = "harbor";
			shot(&v, "harbor");
			v.code = "WXYZ-1234", v.code_title = "discord.com/activate", v.code_words = "on ur phone or pc: type this in n say yes. then discord shows when ur on";
			shot(&v, "harbor_web");
			v.code = "WMW QGM", v.code_title = "our discord server", v.code_words = "type /link there, w this as the code. its good for ten minutes";
			shot(&v, "harbor_bot");
			v.code = 0;
			v.menu = rows, v.menu_rows = 11, v.menu_row = 2, v.menu_title = "settings";
		}
		v.ask = "clear the caches?", v.ask_words = "games make them again when they need them. saves stay";
		shot(&v, "ask");
		v.ask = 0, v.menu = 0;
		manager_open(&some, words[2], 0);
		some.row = some.count / 2;
		if (some.count > 3)
			some.list[1].marked = some.list[2].marked = 1, some.marked = 2;
		v.files = &some, v.waiting = 3;
		shot(&v, "files");
		v.job = &w;
		shot(&v, "job");
		v.typing = 1, v.input = "New Folder", v.input_for = "the new name";
		shot(&v, "input");
		v.typing = 0, v.files = 0;
		snprintf(path, sizeof(path), "%s/apps.json", folder);
		if ((in = fopen(path, "rb")))
		{
			static shop store;
			static char text[200000];
			static shop_version one = { .version = "2026-12-29d", .date = "29-12-2026", .size = 123 << 20, .needs = "Halo: Combat Evolved (US), Gauntlet Dark Legacy (US)" };

			text[fread(text, 1, sizeof(text) - 1, in)] = 0;
			fclose(in);
			shop_begin(&store);
			shop_add(&store, text);
			shop_finish(&store);
			store.list[2].here = SHOP_HERE, store.list[4].here = SHOP_OLD;
			v.store = &store, v.store_title = "everything", v.store_row = 5, v.store_one = &one, v.store_folder = "", v.store_drive = "F: 120 GB free";
			v.job = 0;
			shot(&v, "store");
			v.doing = "asking the store", v.doing_what = "", v.doing_percent = -1;
			shot(&v, "store_busy");
			v.doing = 0, v.store_page = 1;
			v.big = art, v.big_wide = ART_WIDE, v.big_high = ART_WIDE;
			shot(&v, "store_page");
			for (i = 0; i < store.shown_count; i++)
				if (strlen(store.list[i].words) > strlen(store.list[v.store_row].words))
					v.store_row = i;
			v.big_wide = 0, v.store_folder = "F:\\Games\\Some Game With Quite A Long Name", store.list[v.store_row].here = SHOP_OLD;
			shot(&v, "store_old");
			v.doing = "unpacking it", v.doing_what = "data/level 3/textures.bin", v.doing_percent = 43, v.doing_stop = 1;
			shot(&v, "store_get");
			v.doing = 0, v.store_folder = "", strcpy(one.refuse, "thats for ur modchip or ur bios, get it on a pc");
			shot(&v, "store_no");
			v.store = 0, v.store_page = 0;
		}
		v.saver = 1;
		shot(&v, "saver");
	}
	return 0;
}

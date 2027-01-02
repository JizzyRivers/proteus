/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

PREVIEW.C: pictures of every screen without an Xbox, and how long they take.

  cc -O2 -Isrc -Wa,-Isrc -o preview test/preview.c src/screens.c src/proteus.c src/draw.c src/shop.c src/unzip.c test/files_posix.c -lm
  ./preview FOLDER [APPS.json]     writes .bmp files */

#include "draw.h"
#include "proteus.h"
#include "screens.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static const char *folder;
static uint32_t now = 1000;

static void shot(const view *v, const char *name, int wait)
{
	static const uint8_t header[54] = { 'B', 'M', [2] = 0x36, 0xC0, 0x12, [10] = 54, [14] = 40,
		[18] = WIDTH & 255, WIDTH >> 8, [22] = HEIGHT & 255, HEIGHT >> 8, [26] = 1, [28] = 32 };
	char path[300];
	FILE *out;
	int y, frames;
	clock_t start = clock();

	for (frames = 0; frames * 20 < wait; frames++, now += 20)
		screen_draw(v, now);
	snprintf(path, sizeof(path), "%s/%s.bmp", folder, name);
	printf("%-12s %.3f ms\n", name, (clock() - start) * 1000.0 / CLOCKS_PER_SEC / frames);
	if (!(out = fopen(path, "wb")))
		return;
	fwrite(header, 1, 54, out);
	for (y = HEIGHT - 1; y >= 0; y--)
		fwrite(canvas[y], 4, WIDTH, out);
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

	rectangle(0, 0, WIDTH, HEIGHT, SHEET);
	emblem_nomad(0, 0, 1);
	snprintf(path, sizeof(path), "%s/icon.bmp", folder);
	if (!(out = fopen(path, "wb")))
		return;
	fwrite(header, 1, 54, out);
	for (y = 255; y >= 0; y--)
		fwrite(canvas[y], 4, 256, out);
	fclose(out);
}

int main(int count, char **words)
{
	static const char *const names[10] = { "TimeSplitters Future Perfect", "Dog Colonel", "Eleven Lamps", "Harbour Nine",
		"Moth Circuit", "Night Ferry", "Paper Submarine", "Small Gods of Golf",
		"A Name That Is As Long As They Can Get, Number", "WWWWWWWW MMMMMMMM WWWWWWWWW MMMMMMMM WWWWWWWWW" };
	static recomp list[10];
	static recomp_install installs[10];
	view v = { list, installs, .recomps = 10, .version = "0.7", .grip = 1, .room = "F: 31.4 GB free", .what = "F:\\Homebrew" };
	static const char *const features[] = { "online story co-op, 2 players", "a full screen each",
		"pick who u play as in every level", "maps from everybody, in the game", "ur maps under ur own name",
		"WWWWWWWW MMMMMMMM WWWWWWWWW MMMMMMMM WWWWWWWWW" };
	static const char *const next[] = { "updates from inside proteus", "a picture for every game", "second line of it",
		"A Line That Is As Long As They Can Get, Number" };
	int i;

	folder = count > 1 ? words[1] : ".";
	icon();
	for (i = 0; i < 10; i++)
	{
		snprintf(list[i].name, RECOMP_NAME, "%s", names[i]);
		snprintf(list[i].play, RECOMP_NAME, i ? "Two boats" : "TimeSplitters DX");
		snprintf(list[i].version, 16, "%d", 9 - i);
		installs[i].recomp = i;
		installs[i].state = i ? (i + 2) % 5 : INSTALL_READY;
		snprintf(installs[i].folder, PATH_SIZE, i > 7 ? "F:\\Games\\Another Folder\\%s" : "F:\\Homebrew\\%s", i ? names[i] : "TSFP-Online");
	}
	for (i = 0; i < 6; i++)
		snprintf(list[9].feature[i], RECOMP_LINE, "%s", features[i]);
	for (i = 0; i < 4; i++)
		snprintf(list[9].next[i], RECOMP_LINE, "%s", next[i]);
	memcpy(list[0].feature, list[9].feature, sizeof(list[0].feature));
	memcpy(list[0].next, list[9].next, sizeof(list[0].next));
	list[9].features = 6, list[9].nexts = 4, list[0].features = 5, list[0].nexts = 2;
	v.screen = LOOKING, v.can_stop = 1, v.found = 7;
	shot(&v, "looking", 2400);
	v.screen = GAMES, v.can_stop = 0, v.found = 0;
	snprintf(v.looked, sizeof(v.looked), "E F");
	shot(&v, "none", 1000);
	v.seen = 1, v.recomps = 4;
	shot(&v, "none_seen", 1000);
	v.seen = 1533, v.recomps = 10, v.halfway = 1;
	snprintf(v.looked, sizeof(v.looked), "E F G H I J K L M N");
	shot(&v, "none_halfway", 1000);
	v.halfway = 0;
	v.found = 1;
	shot(&v, "home", 1000);
	v.found = 10, v.row = 4;
	shot(&v, "list", 1000);
	v.row = 9, v.bad = 2;
	shot(&v, "list_end", 1000);
	v.row = 7;
	shot(&v, "list_move", 60);
	v.screen = GAME, v.row = 0, v.action_count = 4, installs[0].on = installs[0].away = 1;
	v.actions[0] = PLAY_CUSTOM, v.actions[1] = PLAY_RETAIL, v.actions[2] = SWITCH, v.actions[3] = REMOVE;
	shot(&v, "game", 1000);
	v.screen = FEATURES;
	shot(&v, "features", 1000);
	v.chosen = 9;
	shot(&v, "features_long", 1000);
	v.screen = GAME;
	shot(&v, "game_long", 1000);
	v.chosen = 3, v.action_count = 1, v.actions[0] = PLAY_RETAIL;
	shot(&v, "game_unknown", 1000);
	v.chosen = 0;
	strcpy(list[0].newest, "11"), strcpy(v.newest, "0.7");
	v.screen = GAME, v.action_count = 4, v.actions[0] = PLAY_CUSTOM;
	shot(&v, "new_game", 1000);
	v.screen = GAMES, v.found = 1, v.bad = 0;
	shot(&v, "new_home", 1000);
	v.found = 10, v.row = 0;
	shot(&v, "new_list", 1000);
	list[0].newest[0] = v.newest[0] = 0;
	strcpy(v.link.getting, "a new Online co-op with a long name");
	v.link.got = 43;
	shot(&v, "getting", 400);
	v.link.getting[0] = 0;
	v.screen = NEWS, v.news = NEWS_ITSELF, v.news_count = 1;
	strcpy(v.news_name[0], "proteus 0.9.8");
	shot(&v, "news_itself", 1000);
	v.news = NEWS_GAMES;
	strcpy(v.news_name[0], "halo dx 3");
	shot(&v, "news_one", 1000);
	v.news_count = 6;
	strcpy(v.news_name[1], "timesplitters dx 14"), strcpy(v.news_name[2], "a custom version with quite a long name 1.10");
	shot(&v, "news_many", 1000);
	v.screen = GAMES, v.later = 1, strcpy(v.newest, "0.9.8");
	shot(&v, "later", 400);
	v.newest[0] = v.later = 0;
	v.link.getting[0] = 0;
	{
		static shop store;
		static char text[200000];
		static shop_version one = { .version = "2026-12-29d", .size = 123 << 20 };
		FILE *in = count > 2 ? fopen(words[2], "rb") : 0;

		/* (a page of /api/apps) */
		shop_begin(&store);
		if (in)
		{
			text[fread(text, 1, sizeof(text) - 1, in)] = 0;
			fclose(in);
			shop_add(&store, text);
			shop_finish(&store);
			store.list[2].here = SHOP_HERE, store.list[4].here = SHOP_OLD;
			v.screen = STORE, v.store = &store, v.store_kind = -1, v.row = 3;
			shot(&v, "store", 1000);
			v.screen = STORE_APP, v.store_app = 5, v.store_one = &one;
			strcpy(v.store_drive, "F: 120.4 GB free");
			shot(&v, "store_app", 1000);
			for (i = 0; i < store.count; i++)
				if (strlen(store.list[i].words) > strlen(store.list[v.store_app].words))
					v.store_app = i;
			v.store_skip = 4, strcpy(one.needs, "Halo: Combat Evolved (US), Gauntlet Dark Legacy (US)");
			strcpy(v.store_folder, "F:\\Games\\Some Game With Quite A Long Name"), store.list[v.store_app].here = SHOP_OLD;
			shot(&v, "store_old", 1000);
			v.outcome = WENT_WELL, strcpy(v.notice, "its in F:\\Games\\Some Game With Quite A Long Name");
			shot(&v, "store_done", 1000);
			v.outcome = 0, v.store_folder[0] = 0, strcpy(one.refuse, "thats for ur modchip or ur bios, get it on a pc");
			shot(&v, "store_no", 1000);
		}
		v.screen = STORE, v.store = 0, strcpy(v.notice, "no network: the cable is not in");
		shot(&v, "store_none", 1000);
		v.screen = GAMES, v.row = 0;
	}
	strcpy(v.link.trouble, "no internet: the router is there, the rest is not");
	shot(&v, "no-network", 400);
	v.link.trouble[0] = 0;
	v.screen = WORKING, v.unpacking = v.can_stop = 1, v.what = "igcs_02s.pak";
	for (i = 1; i < 100; i += 16)
	{
		char name[16];

		v.percent = i;
		v.muted = i > 50;
		v.grip = i == 65 ? 0.4f : 1;
		snprintf(name, sizeof(name), "working%02d", i);
		shot(&v, name, 1000);
	}
	v.percent = 1;
	shot(&v, "turning", 360);
	v.screen = GAME, v.outcome = WENT_WELL, v.unpacking = v.muted = 0, v.action_count = 4, v.actions[0] = PLAY_CUSTOM;
	snprintf(v.title, sizeof(v.title), "unpacked, ready");
	snprintf(v.notice, sizeof(v.notice), "next time it starts at once");
	shot(&v, "success", 1000);
	v.outcome = WENT_WRONG;
	snprintf(v.title, sizeof(v.title), "he got away");
	snprintf(v.notice, sizeof(v.notice), "the game's image is damaged or a part is missing");
	shot(&v, "error", 1000);
	v.screen = ACCOUNT, v.outcome = NOTHING;
	shot(&v, "account", 1000);
	v.link.harbor.step = HARBOR_BUSY;
	snprintf(v.link.harbor.words, sizeof(v.link.harbor.words), "asking harbor for a code");
	shot(&v, "account_busy", 1000);
	v.link.harbor.step = HARBOR_CODE;
	snprintf(v.link.harbor.code, sizeof(v.link.harbor.code), "WMWQGM");
	shot(&v, "account_code", 1500);
	v.link.harbor.step = HARBOR_FAILED;
	snprintf(v.link.harbor.words, sizeof(v.link.harbor.words), "this version cannot link yet, get the newest one");
	shot(&v, "account_failed", 1000);
	v.link.harbor.step = HARBOR_IDLE;
	snprintf(v.link.harbor.user, sizeof(v.link.harbor.user), "SomebodyWithAVeryLongName WWWWW");
	snprintf(v.link.harbor.key, sizeof(v.link.harbor.key), "TL6J");
	snprintf(v.link.harbor.name, sizeof(v.link.harbor.name), "Living room");
	shot(&v, "account_linked", 1000);
	{
		here_seen *seen = &v.link.harbor.seen;
		int i;

		seen->discord = DISCORD_NONE;
		seen->unread = 2;
		shot(&v, "discord_none", 1000);
		seen->discord = DISCORD_CODE;
		strcpy(seen->code, "WMWQ-GMWW");
		shot(&v, "discord_web", 1500);
		seen->by_bot = 1;
		strcpy(seen->code, "WMWQGM");
		shot(&v, "discord_bot", 1500);
		seen->discord = DISCORD_WRONG;
		strcpy(seen->words, "That Discord account belongs to another account here");
		shot(&v, "discord_wrong", 1000);
		seen->discord = DISCORD_LINKED, seen->shown = SHOWN_YES;
		strcpy(seen->discord_name, "somebody_with_a_long.name");
		for (i = 0; i < HERE_FRIENDS; i++)
		{
			snprintf(seen->friends[i].name, HERE_NAME, i ? "bob%d" : "WWWWWWWWWWWWWWWWWWWW", i);
			strcpy(seen->friends[i].game, i == 1 ? "Proteus Pharos" : "TimeSplitters DX");
			strcpy(seen->friends[i].text, i == 2 ? "Co-op, The Silent Cartographer" : "");
			seen->friends[i].open = i == 0 || i == 3;
		}
		seen->on = 9;
		strcpy(seen->event, "friday fight night"), seen->event_minutes = 12;
		shot(&v, "discord_friends", 1000);
		seen->on = 1, seen->event_minutes = 0, seen->shown = SHOWN_ASK;
		shot(&v, "discord_one", 1000);
		v.link.harbor.gone = 1;
		shot(&v, "account_gone", 1000);
		v.link.harbor.gone = 0;
		memset(seen, 0, sizeof(*seen));
	}
	snprintf(v.link.harbor.name, sizeof(v.link.harbor.name), "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW");
	shot(&v, "account_long", 1000);
	{
		static patch_game games[12];
		static patch_sheet sheet;
		static const char *const labels[7] = { "480i fix", "720p", "720p, Silverrock", "widescreen", "60 FPS", "Header Edit - Limit RAM 64MB", "WWWWWWWW MMMMMMMM WWWWWWWWW MMMMMMMM WWWWWWWWW" };

		v.patch_game = games;
		v.link.harbor.step = HARBOR_IDLE;
		v.screen = STOCK, v.resting = 0;
		shot(&v, "stock", 1000);
		v.resting = 3;
		shot(&v, "stock_resting", 1000);
		v.outcome = WENT_WELL;
		snprintf(v.title, sizeof(v.title), "all stock");
		snprintf(v.notice, sizeof(v.notice), "3 games are like it was, byte for byte. START puts em back");
		shot(&v, "stock_done", 1000);
		v.outcome = WENT_WRONG;
		snprintf(v.title, sizeof(v.title), "not all of em");
		snprintf(v.notice, sizeof(v.notice), "2 in, 1 did not work. is the game n its patch still there?");
		shot(&v, "stock_bad", 1000);
		v.outcome = NOTHING, v.resting = 0;
		v.screen = PATCH_LIST, v.row = 0;
		shot(&v, "patches_none", 1000);
		v.patches = 676;
		shot(&v, "patches_nogame", 1000);
		for (i = 0; i < 12; i++)
		{
			snprintf(games[i].name, PATCH_NAME, "%s", names[i % 10]);
			snprintf(games[i].folder, PATH_SIZE, "G:\\Games\\%s", names[i % 10]);
			games[i].on = i % 3 == 1;
		}
		v.patch_games = 12, v.row = 4;
		shot(&v, "patches_list", 1000);
		snprintf(sheet.custom.name, RECOMP_NAME, "%s", names[1]);
		sheet.rows = 7, sheet.crc = 0x407F66BC, v.sheet = &sheet, v.screen = PATCHES, v.row = 1;
		for (i = 0; i < 7; i++)
		{
			snprintf(sheet.row[i].label, PATCH_NAME, "%s", labels[i]);
			snprintf(sheet.row[i].author, PATCH_AUTHOR, i == 1 ? "CT24" : "Author Unknown");
			sheet.row[i].parent = i == 5 ? 4 : -1, sheet.row[i].on = i == 1 || i == 3;
			sheet.row[i].heavy = i == 1 || i == 2, sheet.row[i].more = i == 4;
		}
		snprintf(sheet.row[1].about, PATCH_ABOUT, "720p. Some slowdowns in dense areas.");
		shot(&v, "patches", 1000);
		sheet.changed = 1;
		shot(&v, "patches_new", 1000);
		v.outcome = WENT_WRONG;
		snprintf(v.notice, sizeof(v.notice), "720p and widescreen, Nemesis2000 do not go together");
		shot(&v, "patches_clash", 1000);
		v.outcome = NOTHING, sheet.rows = 0, sheet.other = 2;
		shot(&v, "patches_other", 1000);
		sheet.rows = 5, sheet.fit = 3, v.row = 3, v.screen = PATCHES, sheet.changed = 0;
		for (i = 3; i < 5; i++)
			sheet.row[i].out = 1, sheet.row[i].on = 0;
		snprintf(sheet.row[3].about, PATCH_ABOUT, "for A5B0B715, NTSC, JAPAN, PAL");
		snprintf(sheet.mine, sizeof(sheet.mine), "urs is 302E6C4F, v3, all regions");
		shot(&v, "patches_version", 1000);
		v.row = 1, sheet.changed = 1;
		snprintf(sheet.row[1].link, PATCH_LINK, "http://x/hd_config.ini");
		shot(&v, "patches_file", 1000);
		{
			static extras_got got;
			static places at;

			v.got = &got, v.places = &at, got.count = 9, v.row = 2;
			for (i = 0; i < 9; i++)
				snprintf(got.file[i].name, GOT_NAME, "HellMod\\%d FOV\\autoexec.cfg", 90 + i), got.file[i].size = 214 + 90000 * i;
			v.screen = PICK;
			shot(&v, "patches_pick", 1000);
			strcpy(v.getting, "Default.ini");
			strcpy(at.path, "System");
			at.inside = 1, at.rows = 6;
			for (i = 0; i < 6; i++)
				snprintf(at.row[i].name, PLACE_NAME, i < 3 ? "Folder %d" : "Default%d.ini", i), at.row[i].folder = i < 3;
			v.screen = BROWSE;
			shot(&v, "patches_browse", 1000);
			v.row = 0;
		}
		sheet.changed = 0;
		v.screen = WORKING, v.unpacking = 0, v.percent = 40, v.what = "building the custom version";
		shot(&v, "patches_work", 1000);
	}
	return 0;
}

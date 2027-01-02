/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

SCREENS.H: every screen of the launcher, drawn from a description of what is
going on. test/preview.c makes pictures of them on a pc. */

#ifndef SCREENS_H
#define SCREENS_H

#include "extras.h"
#include "linking.h"
#include "patches.h"
#include "recomp.h"
#include "shop.h"
#include "update.h"

enum { LOOKING, GAMES, GAME, WORKING, ACCOUNT, FEATURES, PATCH_LIST, PATCHES, PICK, BROWSE, STOCK, NEWS, STORE, STORE_APP };
/* what the question on NEWS is about: a new launcher, new versions for games, or ones that only have to go in the games */
enum { NEWS_ITSELF = 1, NEWS_GAMES, NEWS_BUILD };
enum { NEWS_NAMES = 4 };
enum { UNPACK, SET_UP, PLAY_CUSTOM, PLAY_RETAIL, SWITCH, REMOVE, ACTIONS };
/* how the last thing it did went: he shows it */
enum { NOTHING, WENT_WELL, WENT_WRONG };

typedef struct
{
	const recomp *list;
	const recomp_install *installs;
	int recomps, bad, found;
	/* for when nothing was found: the drives it looked on, like "E F", and how many
	games there were that it has nothing for. halfway: it was stopped */
	char looked[24];
	int seen, halfway;
	int screen, row, chosen;
	int actions[ACTIONS], action_count;
	int outcome;
	char title[32], notice[80];
	/* while it is busy: percent, below 0 for no idea */
	int percent, unpacking, can_stop;
	const char *what;
	float grip;				/* 1, going to 0 while B is held */
	int muted;
	linking_state link;		/* the network, n the account on xboxhomebrew.store */
	char news_line[HERE_NEWS];	/* a friend's room, a game night, a message: for some seconds */
	char room[24];			/* on the drive of the game */
	/* patches from other people: how many there are, the games they are for, and
	the one that is open */
	int resting;			/* games that everything was taken out of for a while */
	int patches, patch_games, big_memory;
	const patch_game *patch_game;
	const patch_sheet *sheet;
	/* a file for a patch: its name while there is one, what came, and where it goes */
	char getting[GOT_NAME];
	const extras_got *got;
	const places *places;
	const char *version;
	int news, news_count;	/* what is new and waits for a yes, and how many that are */
	char news_name[NEWS_NAMES][UPDATE_NAME];
	int later;				/* the new launcher had a no: it asks again the next time */
	/* the store: what is in it, which kind is shown (-1 all, -2 what is on here), and the one that is open */
	const shop *store;
	int store_kind, store_app, store_skip;	/* skip: lines of its words that are read */
	const shop_version *store_one;
	char store_folder[PATH_SIZE], store_drive[32];	/* where it is, "" if it is not here, or where it would go */
	char newest[RECOMP_VERSION];	/* of the launcher, "" when this is it */
} view;

/* now: a clock in milliseconds */
void screen_draw(const view *what, uint32_t now);

/* which of his shapes belongs to how far it is, 0 to 6 */
int screen_shape(int percent);

#endif

/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

PHAROS.H: the screens of Proteus Pharos, the dashboard: his island, with
everything that is on the drives. Drawn from a description, like screens.h. */

#ifndef PHAROS_H
#define PHAROS_H

#define PHAROS		/* its colors in proteus.h */

#include "about.h"
#include "library.h"
#include "manager.h"
#include "shop.h"
#include "skin.h"

enum { PHAROS_ROWS = 11, MENU_ROWS = 10, KEYS_WIDE = 10, KEYS_HIGH = 4, KEY_SETS = 3, SEARCH_SIZE = 24, INPUT_SIZE = 43, ART_WIDE = 200, ART_HIGH = 283,
	BIG_WIDE = 560, BIG_HIGH = 350, BACK_WIDE = 80, BACK_HIGH = 60 };
/* a page of the gallery that is no picture */
enum { READ_NOTHING, READ_STORY, READ_FACTS, READ_FILM };

/* one line of a menu. state: what it is set to, 0 for nothing. why: a few words about it */
typedef struct { const char *name, *state, *why; } pharos_row;

typedef struct
{
	const library *all;
	int looking, can_stop, found;		/* it goes over the drives */
	const char *what;
	const char *inside;			/* the emulator whose games these are, or 0 */
	int shelf, shelves, row;		/* how many shelves there are to go round */
	int typing, key, keys;			/* the letters are up, and which of them of which set */
	const char *input, *input_for;		/* 0: they are for the search */
	char search[SEARCH_SIZE];
	/* of the one that is picked: ready 0 while it is still coming */
	int ready, art_wide, art_high;		/* 0: there is no picture */
	const uint32_t *art;
	about it;
	/* its video, the picture of this moment. 0: none, or it does not play now */
	const uint32_t *film;
	int film_wide, film_high;
	/* its fan art, out of focus n dark, behind everything: made by pharos_wall. 0: the clay */
	const uint32_t *wall;
	/* year n rating of any in the list, 0 for what is not known. 0: the list only has names */
	void (*fact)(const program *one, int *year, int *rating);
	/* all the pictures of the picked one, one at a time */
	int gallery, page, pages, big_wide, big_high;	/* 0 wide: still coming */
	const uint32_t *big;
	int reading;				/* this page is its words: READ_ */
	int skip;				/* so many lines of them are read */
	const char *caption;
	/* a menu on the glaze, n on the clay how the console is */
	const pharos_row *menu;			/* 0: none */
	const char *menu_title;
	int menu_rows, menu_row;
	/* the files. waiting: what was taken to be put down somewhere */
	const manager *files;			/* 0: not looking at them */
	int waiting, waiting_move;
	/* the store: its list, or with store_page the one that is picked. store_folder: where that one is on here */
	const shop *store;			/* 0: not looking at it */
	const char *store_title, *store_folder, *store_drive;
	int store_row, store_page;
	const shop_version *store_one;
	const work *job;			/* 0 when nothing is copied or so */
	const char *doing, *doing_what;	/* the mods: 0 when they are not busy */
	int doing_percent, doing_stop;	/* -1: no idea how far. stop: B does that */
	/* a question over everything else: A yes, B no */
	const char *ask, *ask_words;
	/* a code to type in somewhere else, over everything: B stops it */
	const char *code, *code_title, *code_words;
	int saver;				/* only his eye, on black */
	char clock[10];
	char address[20];			/* "" while there is no network */
	const char *login;			/* how to get in by ftp */
	const char *trouble;			/* why not */
	int ftp, ftp_people, ftp_busy;
	unsigned ftp_speed;			/* KB a second */
	char ftp_last[64];
	int cpu, board;				/* degrees, 0 when it does not say */
	int memory;				/* MB free */
	int drives;
	struct { char letter; unsigned free, all; } drive[8];	/* MB */
	char notice[80];
	const char *version;
} pharos_view;

void pharos_draw(const pharos_view *what, uint32_t now);
/* 1 after a picture with words on it that go on: skip can go up */
extern int pharos_more;
/* a picture of BACK_WIDE x BACK_HIGH as the wall behind it all, out is WIDTH x HEIGHT */
void pharos_wall(const uint32_t *small, uint32_t *out);

/* what a key of the search types, 8 for the one that takes the last one away */
char pharos_key(int set, int key);
/* after another skin was put on */
void pharos_dress(void);

#endif

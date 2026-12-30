/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

PHAROS.H: the screens of Proteus Pharos, the dashboard: his island, with
everything that is on the drives. Drawn from a description, like screens.h. */

#ifndef PHAROS_H
#define PHAROS_H

#define PHAROS		/* its colors in proteus.h */

#include "about.h"
#include "library.h"

enum { PHAROS_ROWS = 11, KEYS_WIDE = 10, KEYS_HIGH = 4, SEARCH_SIZE = 24, ART_WIDE = 200, ART_HIGH = 283,
	BIG_WIDE = 560, BIG_HIGH = 350 };

typedef struct
{
	const library *all;
	int looking, can_stop, found;		/* it goes over the drives */
	const char *what;
	const char *inside;			/* the emulator whose games these are, or 0 */
	int shelf, shelves, row;		/* how many shelves there are to go round */
	int typing, key;			/* the letters are up, and which of them */
	char search[SEARCH_SIZE];
	/* of the one that is picked: ready 0 while it is still coming */
	int ready, art_wide, art_high;		/* 0: there is no picture */
	const uint32_t *art;
	about it;
	/* all the pictures of the picked one, one at a time */
	int gallery, page, pages, big_wide, big_high;	/* 0 wide: still coming */
	const uint32_t *big;
	int reading;				/* this page is its words */
	const char *caption;
	/* his back room: what can be done, and how the console is */
	int room, room_row;
	const char *room_state[8];		/* ROOM_ROWS: what is behind each, "on" and so on */
	char address[20];			/* "" while there is no network */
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

enum { ROOM_SCAN, ROOM_FTP, ROOM_LOCK, ROOM_RESTART, ROOM_OFF, ROOM_ROWS };

void pharos_draw(const pharos_view *what, uint32_t now);

/* what a key of the search types, 8 for the one that takes the last one away */
char pharos_key(int key);
extern const char *const pharos_shelves[SHELVES];

#endif
